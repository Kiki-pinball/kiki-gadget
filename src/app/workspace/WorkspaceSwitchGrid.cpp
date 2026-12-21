#include "WorkspaceWindowOperations.h"
#include "platform/windows/style/ControlSurface.h"
#include "platform/windows/style/SpecialtyColors.h"
#include "platform/windows/style/SemanticColors.h"
#include "platform/windows/style/Style.h"

namespace ui_style = kiki::native::ui_style;

namespace kiki::native::workspace {

SwitchGridMetrics switchGridMetrics(HWND window, const Context *context) {
    RECT client{};
    GetClientRect(window, &client);
    const bool fixed = useFixedSwitchLayout(context);
    const int count = std::max(1, static_cast<int>(context->switchRows.size()));
    SwitchGridMetrics metrics;
    metrics.columns = fixed ? 30 : std::min(30, count);
    metrics.rows = fixed ? 5 :
        std::max(1, (count + metrics.columns - 1) / metrics.columns);
    const int margin = scaled(window, 12);
    const int availableWidth = std::max(
        1, static_cast<int>(client.right) - margin * 2);
    const int availableHeight = std::max(
        1, static_cast<int>(client.bottom) - margin * 2);
    const int cellByWidth = availableWidth * 100 /
        std::max(1, metrics.columns * 100 + (metrics.columns - 1) * 22);
    const int cellByHeight = availableHeight * 100 /
        std::max(1, metrics.rows * 100 + (metrics.rows - 1) * 68);
    metrics.cell = std::max(scaled(window, 7),
                            std::min(cellByWidth, cellByHeight));
    metrics.xGap = std::max(1, metrics.cell * 22 / 100);
    metrics.yGap = std::max(2, metrics.cell * 68 / 100);
    const int gridWidth = metrics.columns * metrics.cell +
        (metrics.columns - 1) * metrics.xGap;
    const int gridHeight = metrics.rows * metrics.cell +
        (metrics.rows - 1) * metrics.yGap;
    metrics.left = std::max(scaled(window, 4),
                            (static_cast<int>(client.right) - gridWidth) / 2);
    metrics.top = std::max(scaled(window, 4),
                           (static_cast<int>(client.bottom) - gridHeight) / 2);
    return metrics;
}

RECT switchCellRect(HWND window, const Context *context, size_t index) {
    const SwitchGridMetrics metrics = switchGridMetrics(window, context);
    int row = static_cast<int>(index) / metrics.columns;
    int column = static_cast<int>(index) % metrics.columns;
    if (useFixedSwitchLayout(context)) {
        const int slot = fixedSwitchSlot(context->switchRows[index].manualId);
        if (slot >= 0) {
            row = slot / metrics.columns;
            column = slot % metrics.columns;
        }
    }
    const int left = metrics.left + column * (metrics.cell + metrics.xGap);
    const int top = metrics.top + row * (metrics.cell + metrics.yGap);
    return RECT{left, top, left + metrics.cell, top + metrics.cell};
}

int switchAtPoint(HWND window, const Context *context, POINT point) {
    for (size_t index = 0; index < context->switchRows.size(); ++index) {
        const RECT cell = switchCellRect(window, context, index);
        if (PtInRect(&cell, point)) return static_cast<int>(index);
    }
    return -1;
}

std::wstring switchDetail(const RuntimeSwitchState &state) {
    std::wstring text = state.manualId;
    if (!state.name.empty()) text += L"  \u00b7  " + state.name;
    if (!state.address.empty()) text += L"  \u00b7  " + state.address;
    text += state.desiredClosed ? L"  \u00b7  requested HELD" :
                                  L"  \u00b7  not held";
    text += !state.stateKnown ? L"  \u00b7  visible unknown" :
            state.visibleClosed ? L"  \u00b7  visible CLOSED" :
                                  L"  \u00b7  visible open";
    return text;
}

void paintSwitchGrid(HWND window, Context *context, HDC device) {
    RECT client{};
    GetClientRect(window, &client);
    const ToolTheme theme = toolTheme(context);
    const SwitchGridMetrics metrics = switchGridMetrics(window, context);
    const auto dpi = GetDpiForWindow(window);
    const float scale = dpi / 96.f;
    const int size = std::max(scaled(window, 7), metrics.cell * 34 / 100);
    const auto cells = [&](ui_style::Surface2D *surface) {
        for (size_t index = 0; index < context->switchRows.size(); ++index) {
            const auto &state = context->switchRows[index];
            RECT cell = switchCellRect(window, context, index);
            const bool requested = state.desiredClosed;
            const bool visible = state.stateKnown && state.visibleClosed;
            const bool hovered = context->hoveredSwitch == static_cast<int>(index);
            const COLORREF fill = visible ? ui_style::device::activeSwitch :
                requested ? theme.accent : theme.button;
            const COLORREF edge = hovered ? ui_style::card::selectionEdge :
                visible ? ui_style::color::white :
                requested ? theme.text : theme.edge;
            const auto ink = visible ? ui_style::device::activeSwitchText :
                             requested ? theme.well : theme.text;
            const int diameter = std::max(scaled(window, 3), metrics.cell / 3);
            if (surface) {
                const float x = cell.left/scale, y = cell.top/scale;
                const float w = (cell.right-cell.left)/scale, h = (cell.bottom-cell.top)/scale;
                const float radius = diameter/(2*scale);
                surface->box(x, y, w, h, edge, radius);
                const float inset = hovered ? 2.f : 1.f;
                surface->box(x+inset, y+inset, w-2*inset, h-2*inset, fill, std::max(0.f, radius-inset));
                surface->text(x, y+h/2, state.manualId, size/scale, ink, true,
                              DWRITE_TEXT_ALIGNMENT_CENTER, w);
            } else {
                ui_style::fillSurface(device, cell, fill, edge, diameter);
                SetTextColor(device, ink);
                DrawTextW(device, state.manualId.c_str(), -1, &cell,
                          DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
            }
        }
    };
    if (ui_style::drawControl(device, client, dpi, theme.panel,
        [&](auto &surface, float, float) { cells(&surface); })) return;
    const int saved = SaveDC(device);
    SetDCBrushColor(device, theme.panel);
    FillRect(device, &client, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    HFONT font = ui_style::createPixelFont(-size, FW_SEMIBOLD, ui_style::font::bodyFace);
    SelectObject(device, font);
    SetBkMode(device, TRANSPARENT);
    cells(nullptr);
    RestoreDC(device, saved);
    DeleteObject(font);
}

LRESULT CALLBACK switchGridProcedure(HWND window, UINT message, WPARAM wParam,
                                     LPARAM lParam) {
    auto *context = reinterpret_cast<Context *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto *create = reinterpret_cast<const CREATESTRUCTW *>(lParam);
        context = reinterpret_cast<Context *>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(context));
        return TRUE;
    }
    if (!context) return DefWindowProcW(window, message, wParam, lParam);
    switch (message) {
        case WM_PAINT: {
            PAINTSTRUCT paint{};
            HDC device = BeginPaint(window, &paint);
            paintSwitchGrid(window, context, device);
            EndPaint(window, &paint);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_MOUSEMOVE: {
            TRACKMOUSEEVENT tracking{sizeof(tracking), TME_LEAVE, window, 0};
            TrackMouseEvent(&tracking);
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const int hovered = switchAtPoint(window, context, point);
            if (hovered != context->hoveredSwitch) {
                context->hoveredSwitch = hovered;
                if (hovered >= 0 &&
                    static_cast<size_t>(hovered) < context->switchRows.size())
                    SetWindowTextW(GetDlgItem(context->window, IdSwitchStatus),
                        switchDetail(context->switchRows[hovered]).c_str());
                else
                    SetWindowTextW(GetDlgItem(context->window, IdSwitchStatus),
                                   context->switchStatus.c_str());
                InvalidateRect(window, nullptr, FALSE);
            }
            SetCursor(LoadCursorW(nullptr,
                                 hovered >= 0 ? IDC_HAND : IDC_ARROW));
            return 0;
        }
        case WM_MOUSELEAVE:
            context->hoveredSwitch = -1;
            SetWindowTextW(GetDlgItem(context->window, IdSwitchStatus),
                           context->switchStatus.c_str());
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        case WM_LBUTTONDOWN: {
            const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const int selected = switchAtPoint(window, context, point);
            if (selected < 0 ||
                static_cast<size_t>(selected) >= context->switchRows.size())
                return 0;
            const std::wstring id = context->switchRows[selected].manualId;
            SetWindowTextW(GetDlgItem(context->window, IdSwitch), id.c_str());
            if (GetKeyState(VK_SHIFT) < 0) {
                const bool held = context->heldSwitches.count(id) != 0;
                switchAction(context, id.c_str(), !held);
            } else {
                tapSwitch(context, id.c_str());
            }
            refreshSwitchMatrix(context);
            InvalidateRect(window, nullptr, FALSE);
            return 0;
        }
        default:
            return DefWindowProcW(window, message, wParam, lParam);
    }
}

}  // namespace kiki::native::workspace
