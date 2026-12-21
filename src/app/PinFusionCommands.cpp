#include "KikiGadgetOperations.h"
#include "modules/vpx/setup/PinFusionSupport.h"
#include "platform/windows/DataManagement.h"
#include "platform/windows/DisplayControl.h"

namespace kiki::gadget_app {
namespace pf = kiki::native::pinfusion;
namespace {
std::wstring displayValueLabel(size_t index, const std::string &value) {
    if (index == 0) return value == "0" ? L"VPX Score View" : L"Game's own window";
    if (index == 1) return value == "0" ? L"Windowed" : L"Fill monitor";
    if (index == 6) return value == "0" ? L"Off" : L"On";
    return kiki::native::wide(value);
}
}


void showPinFusionDisplaySettings(AppState *state) {
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    if (state->managedVpxProcess || state->runtime->running() ||
        kiki::native::data_management::vpxRunning()) {
        kiki::native::notice::show(state->window, L"Close Visual Pinball before changing display settings.",
            L"Pin-Fusion display", MB_OK | MB_ICONINFORMATION);
        return;
    }
    const auto file = selectedTableFile(state, *table);
    if (file.empty()) return;
    auto path = kiki::native::managed_vpx::existingTableSidecar(file);
    if (path.empty()) { auto sidecar = fs::path(file); sidecar.replace_extension(L".ini"); path = sidecar.wstring(); }
    const auto global = vpxSettingsIniPath(state);
    for (;;) {
        std::vector<kiki::native::choice::Item> choices;
        for (size_t i = 0; i < std::size(pf::displayFields); ++i) {
            const auto &field = pf::displayFields[i];
            auto current = pf::setting(path, global, field.key);
            if (current.empty()) current = std::to_string(field.initial);
            choices.push_back({static_cast<int>(i) + 1, field.label, L"Current: " + displayValueLabel(i, current)});
        }
        choices.push_back({20, L"Monitor", kiki::native::wide(pf::setting(path, global, "DisplayMonitorId"))});
        const auto picked = kiki::native::choice::show(state->window, L"Pin-Fusion display",
            L"Configure this table's game display",
            L"Changes are saved for the next launch. Own-window support depends on the game; other games use VPX Score View.",
            choices, 0, dialogTheme(state));
        if (picked < 1) return;
        std::string key, value;
        if (picked == 20) {
            std::vector<kiki::native::choice::Item> monitors = {
                {1, L"Saved Pin-Fusion position", L"Use the machine's saved display position"},
                {2, L"Game's own position", L"Use the position chosen by the game"}};
            std::vector<std::string> ids = {"-", "none"};
            UINT32 pathCount = 0, modeCount = 0;
            if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) == ERROR_SUCCESS) {
                std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
                std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
                if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(),
                        &modeCount, modes.data(), nullptr) == ERROR_SUCCESS) {
                    for (UINT32 i = 0; i < pathCount; ++i) {
                        const auto &display = paths[i];
                        DISPLAYCONFIG_TARGET_DEVICE_NAME target{};
                        target.header = {DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME, sizeof(target), display.targetInfo.adapterId, display.targetInfo.id};
                        DISPLAYCONFIG_SOURCE_DEVICE_NAME source{};
                        source.header = {DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME, sizeof(source), display.sourceInfo.adapterId, display.sourceInfo.id};
                        if (DisplayConfigGetDeviceInfo(&target.header) != ERROR_SUCCESS ||
                            DisplayConfigGetDeviceInfo(&source.header) != ERROR_SUCCESS) continue;
                        DEVMODEW mode{}; mode.dmSize = sizeof(mode);
                        if (!EnumDisplaySettingsW(source.viewGdiDeviceName, ENUM_CURRENT_SETTINGS, &mode)) continue;
                        const auto id = std::wstring(target.monitorFriendlyDeviceName) + L" [" +
                            std::to_wstring(mode.dmPosition.x) + L", " + std::to_wstring(mode.dmPosition.y) + L"]";
                        ids.push_back(kiki::native::utf8(id));
                        monitors.push_back({static_cast<int>(ids.size()), id, L"Use this monitor"});
                    }
                }
            }
            const auto choice = kiki::native::choice::show(state->window, L"Pin-Fusion monitor",
                L"Choose the game display monitor", L"Window offsets are relative to this monitor.", monitors, 0, dialogTheme(state));
            if (choice < 1 || static_cast<size_t>(choice) > ids.size()) continue;
            key = "DisplayMonitorId"; value = ids[choice - 1];
        } else {
            if (static_cast<size_t>(picked) > std::size(pf::displayFields)) continue;
            auto field = pf::displayFields[picked - 1];
            std::vector<kiki::native::display::Monitor> displays;
            std::wstring monitorError;
            if (kiki::native::display::enumerateMonitors(&displays, &monitorError)) {
                int width = 1280, height = 720;
                for (const auto &display : displays) {
                    width = std::max(width, static_cast<int>(display.widthPixels));
                    height = std::max(height, static_cast<int>(display.heightPixels));
                }
                if (picked == 3 || picked == 5) field.maximum = std::min(32767, width);
                if (picked == 4 || picked == 6) field.maximum = std::min(32767, height);
                if (picked == 5 || picked == 6) field.minimum = -field.maximum;
            }
            key = field.key;
            auto initial = pf::setting(path, global, key);
            if (initial.empty()) initial = std::to_string(field.initial);
            if (field.minimum == 0 && field.maximum == 1) {
                const auto option = kiki::native::choice::show(state->window, L"Pin-Fusion display", field.label,
                    L"Applies to this table on the next launch.",
                    {{1, displayValueLabel(picked - 1, "0"), L""}, {2, displayValueLabel(picked - 1, "1"), L""}},
                    initial == "0" ? 1 : 2, dialogTheme(state));
                if (option < 1) continue;
                value = option == 1 ? "0" : "1";
            } else {
                kiki::native::text_entry::Options options;
                options.acceptLabel = L"Save setting";
                options.detail = L"Allowed range: " + std::to_wstring(field.minimum) + L" to " + std::to_wstring(field.maximum);
                options.problemWith = [field](const std::wstring &text) {
                    return pf::validDisplayValue(field, kiki::native::utf8(text)) ? std::wstring() : L"Enter a whole number in the allowed range.";
                };
                std::wstring entered;
                if (!kiki::native::text_entry::show(state->window, L"Pin-Fusion display", field.label,
                        kiki::native::wide(initial), &entered, dialogTheme(state), options)) continue;
                value = kiki::native::utf8(entered);
            }
        }
        if (kiki::native::data_management::vpxRunning()) {
            kiki::native::notice::show(state->window, L"Visual Pinball started while this dialog was open. Close it before saving.",
                L"Display setting was not saved", MB_OK | MB_ICONINFORMATION);
            return;
        }
        std::wstring error;
        if (!pf::saveDisplayValue(path, key, value, &error))
            kiki::native::notice::show(state->window, error.c_str(), L"Display setting was not saved", MB_OK | MB_ICONERROR);
        else appendStatus(state, L"Saved Pin-Fusion display setting for the next launch.");
    }
}
} // namespace kiki::gadget_app
