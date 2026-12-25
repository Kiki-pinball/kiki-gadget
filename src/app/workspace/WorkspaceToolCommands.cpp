#include "WorkspaceWindowOperations.h"

namespace kiki::native::workspace {

bool handleToolCommand(Context *context, int id, WPARAM wParam) {
    HWND window = context->window;
    if (context->kind == Kind::Topper && id == IdTopperEnabled &&
        HIWORD(wParam) == BN_CLICKED) {
        if (!context->owner->settings || !context->owner->paths) return true;
        const bool previous = context->owner->settings->topperEnabled;
        context->owner->settings->topperEnabled = SendMessageW(
            GetDlgItem(window, IdTopperEnabled), BM_GETCHECK, 0, 0) ==
            BST_CHECKED;
        std::wstring error;
        if (!workbench::saveSettings(*context->owner->paths,
                                     *context->owner->settings, &error)) {
            context->owner->settings->topperEnabled = previous;
            refreshTopperRuntimeControls(context);
            kiki::native::notice::show(window, error.c_str(), L"Topper setting was not saved",
                        MB_OK | MB_ICONERROR);
            return true;
        }
        const workbench::GameSelection *game =
            workbench::findGameSelection(*context->owner->settings,
                                         context->owner->runtimeIdentity, context->owner->tableDirectory);
        if (context->owner->launchSettings)
            context->owner->launchSettings->runtimeOptions =
                rom_launch::effectiveRuntimeOptions(
                    *context->owner->settings, game);
        context->owner->logLine(
            context->owner->settings->topperEnabled
                ? L"optional topper hardware enabled globally for the next game start"
                : L"optional topper hardware disabled globally for the next game start");
        refreshTopperRuntimeControls(context);
        return true;
    }
    if (id == IdPlayfieldLayoutEditor && usesPlayfieldView(context->kind)) {
        openLayoutEditor(context);
        return true;
    }
    if (id == IdPlayfieldReload && usesPlayfieldView(context->kind)) {
        loadPlayfield(context);
        return true;
    }
    if (context->kind == Kind::Devices && id == IdDeviceResetActivity) {
        const auto snapshot = liveDeviceSnapshot(context, {});
        resetDeviceActivity(context, snapshot);
        populateDeviceList(context, snapshot);
        return true;
    }
    if (id >= IdDeviceAll && id <= IdDeviceMotors &&
        context->kind == Kind::Devices) {
        context->deviceView = id - IdDeviceAll;
        context->deviceRows.clear();
        const remote::Snapshot attached = context->owner->remoteSession
            ? context->owner->remoteSession->snapshot()
            : remote::Snapshot{};
        populateDeviceList(
            context, liveDeviceSnapshot(context, attached));
        for (int button : {IdDeviceAll, IdDeviceDrivers, IdDeviceSwitches,
                           IdDeviceLights, IdDeviceMotors})
            InvalidateRect(GetDlgItem(window, button), nullptr, FALSE);
        return true;
    }
    if (id == IdChartDevice && context->kind == Kind::Charts &&
        HIWORD(wParam) == CBN_SELCHANGE) {
        refreshChartControlState(context);
        InvalidateRect(window, nullptr, FALSE);
        return true;
    }
    if (context->kind == Kind::Charts &&
        id >= IdChartThreshold && id <= IdChartWindow &&
        HIWORD(wParam) == EN_KILLFOCUS) {
        BOOL valid = FALSE;
        int value = static_cast<int>(GetDlgItemInt(
            window, id, &valid, FALSE));
        if (id == IdChartThreshold) {
            context->chartThreshold = valid
                ? std::clamp(value, 1, 255) : 250;
            value = context->chartThreshold;
        } else if (id == IdChartDwellOn) {
            context->chartDwellOnMs = valid
                ? std::clamp(value, 0, 10000) : 1200;
            value = context->chartDwellOnMs;
        } else if (id == IdChartDwellOff) {
            context->chartDwellOffMs = valid
                ? std::clamp(value, 0, 10000) : 1500;
            value = context->chartDwellOffMs;
        } else {
            context->chartWindowSeconds = valid
                ? std::clamp(value, 5, 300) : 60;
            value = context->chartWindowSeconds;
        }
        SetDlgItemInt(window, id, static_cast<UINT>(value), FALSE);
        InvalidateRect(window, nullptr, FALSE);
        return true;
    }
    return false;
}

}  // namespace kiki::native::workspace
