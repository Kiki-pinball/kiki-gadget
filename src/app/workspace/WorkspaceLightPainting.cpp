#include "WorkspaceWindowOperations.h"
#include "platform/windows/style/ControlSurface.h"
#include "platform/windows/style/SpecialtyColors.h"
#include "modules/workspace/presentation/LightView.h"

namespace kiki::native::workspace {

void paintLights(Context *context, HDC device, const RECT &client,
                 const remote::Snapshot &remoteState) {
    const ToolTheme theme = toolTheme(context);
        const int margin = scaled(context->window, 14);
        const RECT canvas = playfieldCanvas(context);
        ui_style::toolPanel(context->window, device, canvas, theme, theme.well);
        const auto &lamps = context->lampRows;
        std::vector<light_view::Lamp> view;
        view.reserve(lamps.size());
        for (const auto &lamp : lamps)
            view.push_back({markerKey(lamp), lamp.name, upper(lamp.kind),
                            lamp.value, lamp.active});
        light_view::paint(device, canvas, context->playfieldImage.get(), view,
                          context->playfieldLayout.lamps, context->selectedMarker,
                          scaled(context->window, 100) / 100.0,
                          context->bloomPercent,
                          &context->playfieldLayout.lampPlacements);
        if (!context->selectedMarker.empty()) {
            const auto selectedLamp = std::find_if(
                lamps.begin(), lamps.end(), [&](const auto &lamp) {
                    return markerKey(lamp) == context->selectedMarker;
                });
            std::wstring selectedLabel = context->selectedMarker;
            if (selectedLamp != lamps.end() && !selectedLamp->name.empty())
                selectedLabel += L"  \u00b7  " + selectedLamp->name;
            // An RGB package shows its three live channel levels; the
            // members share the selected channel's marker position.
            if (context->kind == Kind::Expression && selectedLamp != lamps.end()) {
                const auto at = context->playfieldLayout.lamps.find(
                    context->selectedMarker);
                if (at != context->playfieldLayout.lamps.end()) {
                    int levels[3] = {-1, -1, -1};
                    for (const auto &lamp : lamps) {
                        const std::wstring kind = upper(lamp.kind);
                        const int channel = kind == L"RGB_R" ? 0 :
                                            kind == L"RGB_G" ? 1 :
                                            kind == L"RGB_B" ? 2 : -1;
                        if (channel < 0) continue;
                        const auto here = context->playfieldLayout.lamps.find(
                            markerKey(lamp));
                        if (here == context->playfieldLayout.lamps.end() ||
                            std::abs(here->second.x - at->second.x) > 0.000001 ||
                            std::abs(here->second.y - at->second.y) > 0.000001)
                            continue;
                        levels[channel] = static_cast<int>(lamp.value);
                    }
                    if (levels[0] >= 0 || levels[1] >= 0 || levels[2] >= 0)
                        selectedLabel += L"  \u00b7  R " +
                            std::to_wstring(std::max(levels[0], 0)) + L"  G " +
                            std::to_wstring(std::max(levels[1], 0)) + L"  B " +
                            std::to_wstring(std::max(levels[2], 0));
                }
            }
            RECT label{canvas.left + scaled(context->window, 10),
                       canvas.bottom - scaled(context->window, 42),
                       std::min<LONG>(canvas.right - scaled(context->window, 10),
                                      canvas.left + scaled(context->window, 360)),
                       canvas.bottom - scaled(context->window, 10)};
            ui_style::fillSurface(device, label, theme.panel, theme.accent,
                                  scaled(context->window, 2 * ui_style::surface_style::launchpad::compactCorner));
            InflateRect(&label, -scaled(context->window, 10), 0);
            SetTextColor(device, theme.text);
            DrawTextW(device, selectedLabel.c_str(), -1, &label,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE |
                          DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        SetTextColor(device, theme.muted);
        RECT status{margin, toolHeaderHeight(context->window) +
                                scaled(context->window,
                                       context->kind == Kind::Topper ? 82 : 8),
                    client.right - scaled(context->window, 122),
                    toolHeaderHeight(context->window) +
                                scaled(context->window,
                                       context->kind == Kind::Topper ? 108 : 50)};
        std::wstring message;
        if (!context->playfieldError.empty())
            message = context->playfieldError;
        else if (context->owner->tableDirectory.empty())
            message = context->kind == Kind::Topper
                ? L"Choose a game to look for topper artwork."
                : context->kind == Kind::Expression
                ? L"Choose a game to look for its expression lighting."
                : L"Choose a table to load its playfield metadata.";
        else if (!context->playfieldImage)
            message = context->kind == Kind::Topper
                ? L"Topper artwork was not found; live lamps still use the firmware layout."
                : context->kind == Kind::Expression
                ? L"Expression-lighting artwork was not found; live lamps still use the firmware layout."
                : L"Add kiki\\playfield.png; unplaced lamps remain in the staging rail.";
        else if (context->playfieldSource.empty())
            message = L"No playfield.json yet. Choose Edit layout, drag lamps, then Save layout.";
        if (!message.empty())
            DrawTextW(device, message.c_str(), -1, &status,
                      DT_RIGHT | DT_VCENTER | DT_SINGLELINE |
                          DT_END_ELLIPSIS | DT_NOPREFIX);
        wchar_t bloomLabel[32]{};
        swprintf_s(bloomLabel, L"BLOOM  %d%%", context->bloomPercent);
        RECT bloomText{margin,
                       client.bottom - margin - scaled(context->window, 32),
                       margin + scaled(context->window, 94),
                       client.bottom - margin};
        DrawTextW(device, bloomLabel, -1, &bloomText,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        if (context->kind == Kind::Topper) {
            std::wstring motion = L"Slot 13 servo state unavailable";
            if (!context->deviceRows.empty()) {
                const remote::DeviceState &servo = context->deviceRows.front();
                motion = L"Slot 13 servo";
                if (servo.index >= 0)
                    motion += L" DR " + std::to_wstring(servo.index);
                motion += L"  position " +
                    std::to_wstring(static_cast<int>(servo.value));
                motion += servo.active ? L"  moving" : L"  idle";
            }
            RECT motionText{margin + scaled(context->window, 104),
                            client.bottom - margin -
                                scaled(context->window, 32),
                            client.right - margin,
                            client.bottom - margin};
            DrawTextW(device, motion.c_str(), -1, &motionText,
                      DT_RIGHT | DT_VCENTER | DT_SINGLELINE |
                          DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        if (lamps.empty()) {
            SetTextColor(device, theme.muted);
            RECT empty = canvas;
            const std::wstring message = context->kind == Kind::Topper
                ? (remoteState.connected
                    ? L"The attached game has not reported topper lamps yet."
                    : L"Run the selected game or attach to VPX for live topper lamps.")
                : context->kind == Kind::Expression
                ? (remoteState.connected
                    ? L"The attached game has not reported expression lamps yet."
                    : L"Run the selected game or attach to VPX for live expression lighting.")
                : (remoteState.connected
                    ? L"The attached game has not reported any lamps yet."
                    : L"Run a ROM or attach to VPX to overlay live lamps.");
            DrawTextW(device, message.c_str(), -1, &empty,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
        return;
}

}  // namespace kiki::native::workspace
