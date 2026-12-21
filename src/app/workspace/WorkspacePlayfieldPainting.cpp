#include "WorkspaceWindowOperations.h"
#include "platform/windows/style/ControlSurface.h"
#include "platform/windows/style/SpecialtyColors.h"

namespace ui_style = kiki::native::ui_style;

namespace kiki::native::workspace {

void paintSimplePlayfieldOverlay(Context *context, HDC device,
                                 const RECT &client) {
    const ToolTheme theme = toolTheme(context);
    const RECT canvas = playfieldCanvas(context);
    ui_style::toolPanel(context->window, device, canvas, theme, theme.well);
    if (context->playfieldImage) {
        Gdiplus::Graphics graphics(device);
        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
        graphics.DrawImage(
            context->playfieldImage.get(), static_cast<INT>(canvas.left),
            static_cast<INT>(canvas.top),
            static_cast<INT>(canvas.right - canvas.left),
            static_cast<INT>(canvas.bottom - canvas.top));
    }
    const int width = std::max<LONG>(1, canvas.right - canvas.left);
    const int height = std::max<LONG>(1, canvas.bottom - canvas.top);
    std::wstring selectedLabel;
    const auto drawMarker = [&](const std::wstring &key,
                                const std::wstring &label, bool active,
                                std::map<std::wstring, playfield::Point> &positions,
                                COLORREF color) {
        auto found = positions.find(key);
        if (key.empty() || found == positions.end()) return;
        const auto point = found->second;
        const int x = canvas.left + static_cast<int>(point.x * width);
        const int y = canvas.top + static_cast<int>(point.y * height);
        const bool selected = context->selectedMarker == key;
        if (selected)
            selectedLabel = key + (label.empty() ? L"" : L"  \u00b7  " + label);
        const int marker = scaled(context->window, selected ? 11 : 8);
        HBRUSH fill = CreateSolidBrush(active ? color : mixColor(color, theme.well, 20));
        HPEN outline = CreatePen(PS_SOLID, selected ? 3 : 1,
                                 selected ? ui_style::device::selected : theme.edge);
        const auto oldBrush = SelectObject(device, fill);
        const auto oldPen = SelectObject(device, outline);
        Ellipse(device, x - marker, y - marker, x + marker, y + marker);
        SelectObject(device, oldPen);
        SelectObject(device, oldBrush);
        DeleteObject(outline);
        DeleteObject(fill);
        if (selected) {
            RECT markerLabel{x + marker + scaled(context->window, 4),
                             y - scaled(context->window, 12),
                             canvas.right, y + scaled(context->window, 14)};
            SetTextColor(device, theme.text);
            DrawTextW(device, label.c_str(), -1, &markerLabel,
                      DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS |
                          DT_NOPREFIX);
        }
    };
    if (context->kind == Kind::Switches) {
        for (size_t index = 0; index < context->switchRows.size(); ++index) {
            const auto &state = context->switchRows[index];
            drawMarker(upper(state.manualId), state.name,
                       state.stateKnown && state.visibleClosed,
                       context->playfieldLayout.switches, ui_style::device::switchMarker);
        }
    } else {
        for (size_t index = 0; index < context->deviceRows.size(); ++index) {
            const auto &state = context->deviceRows[index];
            drawMarker(markerKey(state), state.name, state.active,
                       *mechanismPositions(context, state),
                       motorish(state) ? ui_style::device::motorMarker : ui_style::device::deviceMarker);
        }
    }
    if (!selectedLabel.empty()) {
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
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS |
                      DT_NOPREFIX);
    }
    SetTextColor(device, theme.muted);
    RECT status{scaled(context->window, 14),
                toolHeaderHeight(context->window) + scaled(context->window, 6),
                client.right - scaled(context->window, 14),
                toolHeaderHeight(context->window) + scaled(context->window, 42)};
    std::wstring message = context->playfieldError;
    if (message.empty() && context->owner->tableDirectory.empty())
        message = L"Choose a table before editing its playfield layout.";
    else if (message.empty() && !context->playfieldImage)
        message = L"Use Layout editor to choose an image and place devices.";
    if (!message.empty())
        DrawTextW(device, message.c_str(), -1, &status,
                  DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS |
                      DT_NOPREFIX);
}

}  // namespace kiki::native::workspace
