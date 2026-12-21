#pragma once

#include "modules/workspace/shell/DialogChrome.h"
#include "platform/windows/dialogs/OwnedDialog.h"
#include "platform/windows/style/FormSurface.h"
#include "platform/windows/style/SetupSurface.h"
#include <commctrl.h>
#include <string>

namespace kiki::gadget_app::setup_dialog {
namespace chrome = native::tool_chrome;
namespace dpi = native::dpi_scaling;
namespace ui = native::ui_style;
namespace style = ui::setup;

inline std::wstring field(HWND window, int id) {
    const auto control = GetDlgItem(window, id);
    std::wstring value(GetWindowTextLengthW(control) + 1, L'\0');
    value.resize(GetWindowTextW(control, value.data(), static_cast<int>(value.size())));
    return value;
}

// Storage and VPX share a native, keyboard-navigable frame. Pages own their
// choices, validation and results. No setup action is run by the frame.
struct Page {
    static constexpr int Minimize = 8498, Close = 8499;
    HWND window = nullptr;
    chrome::ThemeBrushes brushes;
    style::Colors colors{};
    style::Mark icon = style::Mark::Folder;
    std::wstring title, subtitle;
    int primary = IDOK;
    virtual ~Page() = default;
    virtual void arrange(int width, int height) = 0;
    virtual void command(int id) = 0;
    virtual bool drawItem(const DRAWITEMSTRUCT &) const { return false; }

    HWND open(HWND owner, const wchar_t *className, const wchar_t *name, int height,
              chrome::OwnedWindowKind kind = chrome::OwnedWindowKind::Dialog) {
        WNDCLASSW cls{};
        cls.lpfnWndProc = procedure;
        cls.hInstance = GetModuleHandleW(nullptr);
        cls.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
        cls.lpszClassName = className;
        if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return nullptr;
        int width = 640;
        MONITORINFO monitor{sizeof(MONITORINFO), {}, {}, 0};
        if (GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &monitor)) {
            const auto &work = monitor.rcWork;
            width = std::min(width, dpi::logical(dpi::forWindow(owner), work.right-work.left));
            height = std::min(height, dpi::logical(dpi::forWindow(owner), work.bottom-work.top));
        }
        title = name;
        colors = ui::surface_style::colors(brushes.theme());
        window = chrome::createOwnedWindow(cls.hInstance, owner, className, name,
            width, height, this, kind);
        if (!window) return nullptr;
        chrome::applyFrame(window, brushes.theme());
        if (kind == chrome::OwnedWindowKind::Utility)
            add(L"BUTTON", L"Minimize", WS_TABSTOP, Minimize);
        add(L"BUTTON", L"Close", WS_TABSTOP, Close);
        return window;
    }

    HWND add(const wchar_t *kind, const wchar_t *text, DWORD flags, int id) {
        const auto child = chrome::addChild(window, GetModuleHandleW(nullptr), kind, text, flags, id);
        if (child && !lstrcmpiW(kind, L"BUTTON") && (flags & BS_TYPEMASK) == BS_PUSHBUTTON) {
            native::dialog_chrome::watchButton(child);
        }
        if (child && !lstrcmpiW(kind, L"BUTTON") && (flags & BS_TYPEMASK) == BS_AUTOCHECKBOX) {
            auto theme = brushes.theme();
            theme.background = colors.bottom;
            theme.accent = colors.accent;
            theme.text = colors.text;
            chrome::applyCheckBoxTheme(child, theme);
        }
        return child;
    }

    void place(int id, int x, int y, int w, int h) const {
        dpi::place(GetDlgItem(window, id), dpi::forWindow(window), {x, y, w, h});
    }

    void layout() {
        RECT client{};
        GetClientRect(window, &client);
        const UINT scale = dpi::forWindow(window);
        const int w = dpi::logical(scale, client.right), h = dpi::logical(scale, client.bottom);
        native::owned_dialog::roundCorners(window, client.right, client.bottom,
            dpi::pixels(scale, ui::window::dialogCorner), &colors.line);
        place(Close, w-58, 27, 34, 34);
        if (GetDlgItem(window, Minimize)) place(Minimize, w-100, 27, 34, 34);
        arrange(w, h);
        RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
    }

    void footer(int w, int h, int width = 172) const {
        place(IDOK, w-style::inset-width, h-style::footer, width, ui::surface_style::actionHeight);
        place(IDCANCEL, w-style::inset-width-116, h-style::footer, 104, ui::surface_style::actionHeight);
    }

    void run(HWND owner, int first) {
        native::owned_dialog::runLoop(owner, window, GetDlgItem(window, first));
        if (IsWindow(window)) DestroyWindow(window);
    }

    void label(const DRAWITEMSTRUCT &item, std::wstring_view text, COLORREF ink, bool bold) const {
        ui::drawLabel(item.hDC, item.rcItem, dpi::forWindow(window), text, colors.bottom, ink,
                      ui::surface_style::secondary, bold);
    }

private:
    void paint(HDC dc, const RECT &client) const {
        const int reserved = GetDlgItem(window, Minimize) ? 110 : 68;
        if (!ui::drawControl(dc, client, dpi::forWindow(window), colors.bottom,
                [&](auto &s, float w, float) { style::header(s, w, colors, icon, title, subtitle, reserved); }))
            chrome::paintHeader(window, dc, client, brushes.theme(), title.c_str(), reserved);
    }

    // WM_PRINT omits the nonclient panel of each native single-line field.
    void printFields(HDC dc) const {
        for (HWND child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
            wchar_t kind[16]{};
            const auto flags = GetWindowLongPtrW(child, GWL_STYLE);
            GetClassNameW(child, kind, 16);
            if (!(flags & WS_VISIBLE) || lstrcmpiW(kind, L"EDIT") || (flags & ES_MULTILINE)) continue;
            RECT r{};
            GetWindowRect(child, &r);
            MapWindowPoints(nullptr, window, reinterpret_cast<POINT *>(&r), 2);
            const auto &theme = brushes.theme();
            ui::drawPanel(dc, r, dpi::forWindow(window), colors.bottom, theme.panel, theme.edge,
                          chrome::scaled(window, 2*ui::form::corner));
        }
    }

    void draw(DRAWITEMSTRUCT item) const {
        const bool hover = native::dialog_chrome::hovered(item.hwndItem);
        if (hover) item.itemState |= ODS_HOTLIGHT;
        if (drawItem(item)) return;
        if (item.CtlID == Close || item.CtlID == Minimize) {
            const auto glyph = item.CtlID == Close ? ui::WindowGlyph::Close : ui::WindowGlyph::Minimize;
            if (style::captionButton(item, colors, glyph, hover)) return;
        } else if (item.CtlType == ODT_BUTTON &&
                   style::action(item, colors, static_cast<int>(item.CtlID) == primary, hover)) return;
        chrome::drawStandardButton(&item, brushes.theme(), {0, Close, Minimize, primary});
    }

    static LRESULT CALLBACK procedure(HWND w, UINT message, WPARAM wp, LPARAM lp) {
        auto *p = reinterpret_cast<Page *>(GetWindowLongPtrW(w, GWLP_USERDATA));
        if (message == WM_NCCREATE) {
            p = static_cast<Page *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
            p->window = w;
            SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(p));
        }
        if (!p) return DefWindowProcW(w, message, wp, lp);
        if (message == WM_NCHITTEST) {
            const int icons[] = {Minimize, Close};
            return chrome::hitTest(w, lp, icons, 2, {false, style::headerHeight});
        }
        LRESULT result;
        if (native::owned_dialog::handleFrame(w, message, wp, lp,
            chrome::scaled(w, style::headerHeight), &result)) return result;
        switch (message) {
        case WM_PAINT:
            chrome::paintBuffered(w, [&](HDC dc, const RECT &r) { p->paint(dc, r); });
            return 0;
        case WM_PRINTCLIENT: {
            RECT r{};
            GetClientRect(w, &r);
            p->paint(reinterpret_cast<HDC>(wp), r);
            p->printFields(reinterpret_cast<HDC>(wp));
            return 0;
        }
        case WM_ERASEBKGND: return 1;
        case WM_CTLCOLORSTATIC: case WM_CTLCOLORBTN: case WM_CTLCOLOREDIT:
            return chrome::colorChild(message, wp, lp, p->brushes.theme(),
                                      p->brushes.background(), p->brushes.panel());
        case WM_DRAWITEM: p->draw(*reinterpret_cast<const DRAWITEMSTRUCT *>(lp)); return TRUE;
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED && GetDlgItem(w, IDCANCEL)) p->layout();
            return 0;
        case WM_DPICHANGED:
            dpi::applySuggestedBounds(w, lp);
            chrome::refreshChildFonts(w);
            p->layout();
            return 0;
        case DM_GETDEFID: {
            const auto focus = GetFocus();
            const bool button = focus && GetParent(focus) == w &&
                (GetWindowLongPtrW(focus, GWL_STYLE) & BS_TYPEMASK) == BS_OWNERDRAW;
            return MAKELRESULT(button ? GetDlgCtrlID(focus) : p->primary, DC_HASDEFID);
        }
        case WM_CLOSE: DestroyWindow(w); return 0;
        case WM_COMMAND:
            if (HIWORD(wp) != BN_CLICKED) break;
            if (LOWORD(wp) == Close || LOWORD(wp) == IDCANCEL) DestroyWindow(w);
            else if (LOWORD(wp) == Minimize) ShowWindow(w, SW_MINIMIZE);
            else p->command(LOWORD(wp));
            return 0;
        }
        return DefWindowProcW(w, message, wp, lp);
    }
};

} // namespace kiki::gadget_app::setup_dialog
