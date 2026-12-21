#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "DisplayControl.h"
#include "DisplayScalingMath.h"
#include "PortableEnvironment.h"

#include <cstdint>
#include <cstring>

namespace kiki::native::display {

namespace {

// Private DisplayConfigGetDeviceInfo request the Settings app uses to read a
// display source's DPI scale. The type sits below the documented range and
// the layout was recovered by inspecting the Settings app; the size checks
// guard the exact packet the kernel validates against.
constexpr auto kGetSourceDpiScale = static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(-3);
constexpr auto kSetSourceDpiScale = static_cast<DISPLAYCONFIG_DEVICE_INFO_TYPE>(-4);

struct SourceDpiScaleGet {
    DISPLAYCONFIG_DEVICE_INFO_HEADER header;
    std::int32_t minScaleRel;
    std::int32_t curScaleRel;
    std::int32_t maxScaleRel;
};
static_assert(sizeof(SourceDpiScaleGet) == 0x20, "kernel expects a 32-byte scale query");

struct SourceDpiScaleSet {
    DISPLAYCONFIG_DEVICE_INFO_HEADER header;
    std::int32_t scaleRel;
};
static_assert(sizeof(SourceDpiScaleSet) == 0x18, "kernel expects a 24-byte scale update");

void report(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

std::wstring displayChangeMessage(LONG status) {
    switch (status) {
    case DISP_CHANGE_RESTART: return L"Windows must restart before the change takes effect.";
    case DISP_CHANGE_BADMODE: return L"The display driver does not support that orientation.";
    case DISP_CHANGE_NOTUPDATED: return L"Windows could not save the setting to the registry.";
    case DISP_CHANGE_BADFLAGS: return L"Windows rejected the display change flags.";
    case DISP_CHANGE_BADPARAM: return L"Windows rejected the display mode parameters.";
    case DISP_CHANGE_BADDUALVIEW: return L"The change is not allowed on this multi-monitor system.";
    case DISP_CHANGE_FAILED: return L"The display driver refused the change.";
    default: return L"Display change failed with status " + std::to_wstring(status) + L".";
    }
}

int degreesFromOrientation(DWORD orientation) {
    switch (orientation) {
    case DMDO_90: return 90;
    case DMDO_180: return 180;
    case DMDO_270: return 270;
    default: return 0;
    }
}

bool orientationFromDegrees(int degrees, DWORD *orientation) {
    switch (degrees) {
    case 0: *orientation = DMDO_DEFAULT; return true;
    case 90: *orientation = DMDO_90; return true;
    case 180: *orientation = DMDO_180; return true;
    case 270: *orientation = DMDO_270; return true;
    default: return false;
    }
}

bool landscape(DWORD orientation) {
    return orientation == DMDO_DEFAULT || orientation == DMDO_180;
}

bool currentMode(const std::wstring &deviceName, DEVMODEW *mode, std::wstring *error) {
    std::memset(mode, 0, sizeof(*mode));
    mode->dmSize = sizeof(*mode);
    if (EnumDisplaySettingsExW(deviceName.c_str(), ENUM_CURRENT_SETTINGS, mode, 0)) return true;
    report(error, L"Windows reported no current mode for " + deviceName + L".");
    return false;
}

// Active display-config paths. The buffer sizes can change between the size
// query and the read while a monitor is plugged in, so the read is retried.
bool activePaths(std::vector<DISPLAYCONFIG_PATH_INFO> *paths) {
    for (int attempt = 0; attempt < 3; ++attempt) {
        UINT32 pathCount = 0, modeCount = 0;
        if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS)
            return false;
        paths->assign(pathCount, {});
        std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
        const LONG status = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths->data(),
                                               &modeCount, modes.data(), nullptr);
        if (status == ERROR_SUCCESS) {
            paths->resize(pathCount);
            return true;
        }
        if (status != ERROR_INSUFFICIENT_BUFFER) return false;
    }
    return false;
}

bool readScaleSteps(LUID adapterId, UINT32 sourceId, ScaleSteps *steps, LONG *status) {
    SourceDpiScaleGet query{};
    query.header.type = kGetSourceDpiScale;
    query.header.size = sizeof(query);
    query.header.adapterId = adapterId;
    query.header.id = sourceId;
    *status = DisplayConfigGetDeviceInfo(&query.header);
    if (*status != ERROR_SUCCESS) return false;
    steps->minRel = query.minScaleRel;
    steps->curRel = query.curScaleRel;
    steps->maxRel = query.maxScaleRel;
    return true;
}

// Fills the display-config half of a monitor whose GDI name matches a path's
// source, i.e. the EDID friendly name and the DPI scaling target.
void attachDisplayConfig(const std::vector<DISPLAYCONFIG_PATH_INFO> &paths, Monitor *monitor) {
    for (const auto &path : paths) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
        source.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
        source.header.size = sizeof(source);
        source.header.adapterId = path.sourceInfo.adapterId;
        source.header.id = path.sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS ||
            monitor->deviceName != source.viewGdiDeviceName)
            continue;
        DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
        target.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        target.header.size = sizeof(target);
        target.header.adapterId = path.targetInfo.adapterId;
        target.header.id = path.targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&target.header) == ERROR_SUCCESS) {
            if (target.monitorFriendlyDeviceName[0])
                monitor->friendlyName = target.monitorFriendlyDeviceName;
            monitor->monitorPath = target.monitorDevicePath;
        }
        monitor->adapterId = path.sourceInfo.adapterId;
        monitor->sourceId = path.sourceInfo.id;
        monitor->scalable = true;
        ScaleSteps steps;
        LONG status = ERROR_SUCCESS;
        if (readScaleSteps(monitor->adapterId, monitor->sourceId, &steps, &status)) {
            const ScaleRange range = scaleRangeFromRelative(steps);
            monitor->scalePercent = range.current;
            monitor->recommendedPercent = range.recommended;
            monitor->minimumPercent = range.minimum;
            monitor->maximumPercent = range.maximum;
        }
        return;
    }
}

}  // namespace

bool enumerateMonitors(std::vector<Monitor> *monitors, std::wstring *error) {
    monitors->clear();
    std::vector<DISPLAYCONFIG_PATH_INFO> paths;
    const bool configKnown = activePaths(&paths);
    for (DWORD index = 0;; ++index) {
        DISPLAY_DEVICEW adapter{};
        adapter.cb = sizeof(adapter);
        if (!EnumDisplayDevicesW(nullptr, index, &adapter, 0)) break;
        if (!(adapter.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) ||
            (adapter.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER))
            continue;
        Monitor monitor;
        monitor.deviceName = adapter.DeviceName;
        monitor.friendlyName = adapter.DeviceString;
        monitor.primary = (adapter.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) != 0;
        DEVMODEW mode{};
        if (currentMode(monitor.deviceName, &mode, nullptr)) {
            monitor.orientationDegrees = degreesFromOrientation(mode.dmDisplayOrientation);
            monitor.widthPixels = mode.dmPelsWidth;
            monitor.heightPixels = mode.dmPelsHeight;
        }
        if (configKnown) attachDisplayConfig(paths, &monitor);
        monitors->push_back(std::move(monitor));
    }
    if (monitors->empty()) {
        report(error, L"Windows reported no display attached to the desktop.");
        return false;
    }
    return true;
}

bool setOrientation(const std::wstring &deviceName, int degrees, std::wstring *error) {
    DWORD orientation = DMDO_DEFAULT;
    if (!orientationFromDegrees(degrees, &orientation)) {
        report(error, L"Rotation must be 0, 90, 180 or 270 degrees.");
        return false;
    }
    DEVMODEW mode{};
    if (!currentMode(deviceName, &mode, error)) return false;
    if (mode.dmDisplayOrientation == orientation) return true;
    // The current mode reports the rotated size, so crossing between
    // landscape and portrait needs the axes swapped to stay a valid mode.
    if (landscape(mode.dmDisplayOrientation) != landscape(orientation)) {
        const DWORD width = mode.dmPelsWidth;
        mode.dmPelsWidth = mode.dmPelsHeight;
        mode.dmPelsHeight = width;
    }
    mode.dmDisplayOrientation = orientation;
    mode.dmFields = DM_DISPLAYORIENTATION | DM_PELSWIDTH | DM_PELSHEIGHT;
    const LONG status = ChangeDisplaySettingsExW(deviceName.c_str(), &mode, nullptr,
                                                 CDS_UPDATEREGISTRY, nullptr);
    if (status == DISP_CHANGE_SUCCESSFUL) return true;
    report(error, L"Could not rotate " + deviceName + L": " + displayChangeMessage(status));
    return false;
}

bool setScalePercent(const Monitor &monitor, unsigned percent, std::wstring *error) {
    if (!monitor.scalable) {
        report(error, L"Windows did not expose a scaling target for " + monitor.deviceName + L".");
        return false;
    }
    // Re-read the range instead of trusting the enumerated snapshot: the
    // recommendation moves when Windows re-detects the monitor.
    ScaleSteps steps;
    LONG status = ERROR_SUCCESS;
    if (!readScaleSteps(monitor.adapterId, monitor.sourceId, &steps, &status)) {
        report(error, L"Could not read the scale range of " + monitor.deviceName + L": " +
                          windowsError(static_cast<DWORD>(status)));
        return false;
    }
    int scaleRel = 0;
    if (!relativeForPercent(steps, percent, &scaleRel)) {
        report(error, std::to_wstring(percent) + L"% is not a Windows scale step.");
        return false;
    }
    if (scaleRel == steps.curRel) return true;
    SourceDpiScaleSet update{};
    update.header.type = kSetSourceDpiScale;
    update.header.size = sizeof(update);
    update.header.adapterId = monitor.adapterId;
    update.header.id = monitor.sourceId;
    update.scaleRel = scaleRel;
    status = DisplayConfigSetDeviceInfo(&update.header);
    if (status == ERROR_SUCCESS) return true;
    report(error, L"Could not change the scale of " + monitor.deviceName + L": " +
                      windowsError(static_cast<DWORD>(status)));
    return false;
}

}  // namespace kiki::native::display
