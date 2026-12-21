#pragma once

#include "platform/windows/style/FormSurface.h"
#include "modules/runtime/sessions/SwitchHistory.h"
#include "platform/windows/SlimScrollBar.h"
#include <climits>
#include <functional>
#include <iomanip>
#include <sstream>

namespace kiki::native::switch_history {

// Only visible rows are painted. There is no native scroll surface or an
// unbounded accessibility tree for UI Automation to enumerate.
class HistoryPane {
public:
    HWND window = nullptr;
    slim_scroll_bar::Bar bar;
    bool follow = true;
    int selection = -1;
    tool_theme::Theme theme = tool_theme::kDefaultTheme;
    std::function<void(const Edge &)> selected;
    const std::vector<Edge> *edges = nullptr;
    const std::vector<std::size_t> *indices = nullptr;

    HWND create(HWND parent, HINSTANCE instance, int id, const wchar_t *name) {
        WNDCLASSW cls{};
        cls.lpfnWndProc = procedure; cls.hInstance = instance;
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW); cls.lpszClassName = L"KikiSwitchHistoryPane";
        if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return nullptr;
        return CreateWindowExW(0, cls.lpszClassName, name, WS_CHILD | WS_VISIBLE | WS_TABSTOP,
            0, 0, 1, 1, parent, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance, this);
    }
    int count() const {
        return static_cast<int>(std::min<std::size_t>(INT_MAX, indices ? indices->size() : edges ? edges->size() : 0));
    }
    std::size_t index(int row) const { return indices ? (*indices)[row] : static_cast<std::size_t>(row); }
    int scale(int n) const { return dpi_scaling::scaled(window, n); }
    void refresh() {
        if (!window) return;
        RECT r{}; GetClientRect(window, &r);
        bar.track = {r.right - scale(ui_style::scroll::outerInset + ui_style::scroll::width), scale(4),
                     r.right - scale(ui_style::scroll::outerInset), r.bottom - scale(4)};
        bar.total = count();
        bar.page = std::max(1, static_cast<int>(r.bottom - scale(8)) / scale(48));
        bar.position = follow ? bar.maximum() : std::clamp(bar.position, 0, bar.maximum());
        if (selection >= count()) selection = -1;
        InvalidateRect(window, nullptr, FALSE);
    }
    void scrollTo(int position) {
        follow = false; bar.position = std::clamp(position, 0, bar.maximum()); refresh();
    }
    void paint(HDC dc) const {
        RECT r{}; GetClientRect(window, &r);
        const int saved = SaveDC(dc);
        HBRUSH background = CreateSolidBrush(theme.panel);
        FillRect(dc, &r, background); DeleteObject(background);
        SetBkMode(dc, TRANSPARENT);
        SelectObject(dc, font_ ? font_ : GetStockObject(DEFAULT_GUI_FONT));
        RECT text{scale(ui_style::form::rowPadding), scale(8), r.right - scale(12), r.bottom};
        if (bar.maximum()) text.right = bar.track.left - scale(4);
        if (!count()) {
            SetTextColor(dc, theme.muted);
            DrawTextW(dc, indices ? L"No events match this filter." : L"Waiting for switch events…", -1,
                &text, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);
        }
        for (int row = bar.position; row < std::min(count(), bar.position + bar.page); ++row) {
            const auto ordinal = index(row);
            const auto &edge = (*edges)[ordinal];
            const int top = scale(4) + (row - bar.position) * scale(48);
            if (selection == row) {
                RECT highlight{scale(3), top, text.right + scale(3), top + scale(46)};
                ui_style::form::highlight(window, dc, highlight, theme);
            }
            std::wostringstream label;
            label << L"#" << ordinal + 1 << L"   " << std::fixed << std::setprecision(6)
                  << static_cast<double>(edge.timestampNs >= edges->front().timestampNs ?
                      edge.timestampNs - edges->front().timestampNs : 0) / 1.0e9
                  << L" s   ·   " << (edge.closed ? L"Held" : L"Released");
            RECT line{text.left, top + scale(2), text.right, top + scale(22)};
            SetTextColor(dc, theme.muted);
            DrawTextW(dc, label.str().c_str(), -1, &line, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            line.top = top + scale(23); line.bottom = top + scale(45);
            SetTextColor(dc, theme.text);
            const auto name = edge.manualId + L" · " + edge.name;
            DrawTextW(dc, name.c_str(), -1, &line, DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }
        bar.paint(dc, GetDpiForWindow(window), {theme.panel, theme.button, theme.muted, theme.accent});
        if (GetFocus() == window) { InflateRect(&r, -1, -1); DrawFocusRect(dc, &r); }
        RestoreDC(dc, saved);
    }
private:
    HFONT font_ = nullptr;
    void select(int row) {
        if (row < 0 || row >= count()) return;
        selection = row;
        const auto &edge = (*edges)[index(row)];
        if (selected) selected(edge);
        InvalidateRect(window, nullptr, FALSE);
    }
    static LRESULT CALLBACK procedure(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
        auto *self = reinterpret_cast<HistoryPane *>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (msg == WM_NCCREATE) {
            self = static_cast<HistoryPane *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
            self->window = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        if (!self) return DefWindowProcW(window, msg, wp, lp);
        int next = self->bar.position;
        if (self->bar.pointer(window, msg, lp, &next)) {
            if (next != self->bar.position) self->scrollTo(next);
            return 0;
        }
        switch (msg) {
            case WM_SIZE: self->refresh(); return 0;
            case WM_SETFONT: self->font_ = reinterpret_cast<HFONT>(wp); self->refresh(); return 0;
            case WM_GETFONT: return reinterpret_cast<LRESULT>(self->font_);
            case WM_GETDLGCODE: return DLGC_WANTARROWS;
            case WM_ERASEBKGND: return 1;
            case WM_PRINTCLIENT: self->paint(reinterpret_cast<HDC>(wp)); return 0;
            case WM_PAINT: {
                PAINTSTRUCT ps{}; HDC dc = BeginPaint(window, &ps);
                RECT r{}; GetClientRect(window, &r);
                HDC memory = CreateCompatibleDC(dc);
                HBITMAP bitmap = CreateCompatibleBitmap(dc, std::max<LONG>(1, r.right), std::max<LONG>(1, r.bottom));
                auto old = SelectObject(memory, bitmap);
                self->paint(memory); BitBlt(dc, 0, 0, r.right, r.bottom, memory, 0, 0, SRCCOPY);
                SelectObject(memory, old); DeleteObject(bitmap); DeleteDC(memory); EndPaint(window, &ps); return 0;
            }
            case WM_MOUSEWHEEL:
                self->scrollTo(self->bar.position - GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA * 3); return 0;
            case WM_LBUTTONDOWN:
                SetFocus(window); self->follow = false;
                self->select(self->bar.position + (GET_Y_LPARAM(lp) - self->scale(4)) / self->scale(48)); return 0;
            case WM_KEYDOWN: {
                int row = self->selection >= 0 ? self->selection : self->bar.position;
                switch (wp) {
                    case VK_UP: --row; break;
                    case VK_DOWN: ++row; break;
                    case VK_PRIOR: row -= self->bar.page; break;
                    case VK_NEXT: row += self->bar.page; break;
                    case VK_HOME: row = 0; break;
                    case VK_END: row = self->count() - 1; break;
                    default: return DefWindowProcW(window, msg, wp, lp);
                }
                row = std::clamp(row, 0, std::max(0, self->count() - 1));
                self->scrollTo(row < self->bar.position ? row : row >= self->bar.position + self->bar.page ?
                    row - self->bar.page + 1 : self->bar.position);
                self->select(row); return 0;
            }
            case WM_SETFOCUS: case WM_KILLFOCUS: InvalidateRect(window, nullptr, FALSE); break;
            case WM_NCDESTROY: self->window = nullptr; break;
        }
        return DefWindowProcW(window, msg, wp, lp);
    }
};

} // namespace kiki::native::switch_history
