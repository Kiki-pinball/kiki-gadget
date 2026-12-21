#include "VpsPanel.h"
#include "platform/windows/dialogs/Notice.h"
#include "platform/windows/style/Style.h"
#include <shellapi.h>
#include <algorithm>
#include <cstring>

namespace kiki::gadget_app::vps_ui {

bool copyDraft(HWND owner, const std::wstring &body) {
    const size_t length = (body.size() + 1) * sizeof(wchar_t);
    HGLOBAL block = GlobalAlloc(GMEM_MOVEABLE, length);
    if (!block) return false;
    if (auto *bytes = GlobalLock(block)) {
        std::memcpy(bytes, body.c_str(), length);
        GlobalUnlock(block);
        if (OpenClipboard(owner)) {
            const bool copied = EmptyClipboard() && SetClipboardData(CF_UNICODETEXT, block);
            CloseClipboard();
            if (copied) return true;
        }
    }
    GlobalFree(block);
    return false;
}

bool openSite(HWND owner, const std::wstring &url) {
    if ((url.rfind(L"https://", 0) == 0 || url.rfind(L"http://", 0) == 0) &&
        url.find_first_of(L"\"\r\n\t\\") == url.npos && url.find(L'\0') == url.npos &&
        reinterpret_cast<INT_PTR>(ShellExecuteW(owner, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32)
        return true;
    native::notice::show(owner, L"Could not open this page. Check your default browser and try again.",
                         L"Download from VPS", MB_OK | MB_ICONWARNING);
    return false;
}

std::wstring joined(const std::vector<std::wstring> &names, const wchar_t *delimiter) {
    std::wstring result;
    for (const auto &name : names) {
        if (name.empty()) continue;
        if (!result.empty()) result += delimiter;
        result += name;
    }
    return result;
}

Panel::Panel(std::filesystem::path directory, std::wstring scheme, int w, int h)
    : palette(std::move(scheme)), config(std::move(directory)), width(w), height(h) {}
Panel::~Panel() {
    releaseBuffer();
    if (inputFont) DeleteObject(inputFont);
}

void Panel::open(HWND owner) {
    MONITORINFO monitor{sizeof(monitor), {}, {}, 0};
    float scale = 1;
    if (GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &monitor)) {
        const auto &work = monitor.rcWork;
        scale = std::min({scale, (work.right - work.left - 12.f) / chrome::scaled(owner, width),
                          (work.bottom - work.top - 12.f) / chrome::scaled(owner, height)});
    }
    show(owner, palette, static_cast<int>(width * scale), static_cast<int>(height * scale));
}

void Panel::create() {
    ShowWindow(control(Status), SW_HIDE);
    colors = style::colors(brushes.theme());
    HIGHCONTRASTW hc{sizeof(hc), 0, nullptr};
    SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0);
    featured = native::tool_theme::featuredActionButton(palette, false, (hc.dwFlags & HCF_HIGHCONTRASTON) != 0);
    SetWindowSubclass(control(Close), face, 1, reinterpret_cast<DWORD_PTR>(this));
    setup();
    ready = true;
}

void Panel::layout() {
    if (painting) { pendingLayout = true; return; }
    RECT r{};
    if (!ready || !GetClientRect(window, &r) || !r.right || !r.bottom) return;
    if (cx != r.right || cy != r.bottom) {
        releaseBuffer();
        cx = r.right;
        cy = r.bottom;
        HDC dc = GetDC(window);
        surface = CreateCompatibleDC(dc);
        bitmap = CreateCompatibleBitmap(dc, cx, cy);
        ReleaseDC(window, dc);
        if (bitmap && surface) original = SelectObject(surface, bitmap);
    }
    auto previous = std::move(buttons);
    buttons.clear();
    button(Close, L"Close", {width - 61, 14, 38, 38}, Look::Tool, Icon::Close);
    arrange();
    for (const auto &[id, ignored] : previous)
        if (!buttons.count(id)) ShowWindow(control(id), SW_HIDE);
    redraw();
}

RECT Panel::pixels(Bounds b) const {
    return {MulDiv(b.x, cx, width), MulDiv(b.y, cy, height),
            MulDiv(b.x + b.w, cx, width), MulDiv(b.y + b.h, cy, height)};
}

// The monitor work area can constrain a dialog below the desktop DPI.
// Match the native edit's text to the scaled DirectWrite labels beside it.
void Panel::scaleInput(int id) {
    const int size = MulDiv(ui::font::bodyPixels, cy, height);
    const auto child = control(id);
    if (inputFont && size == inputPixels &&
        reinterpret_cast<HFONT>(SendMessageW(child, WM_GETFONT, 0, 0)) == inputFont) return;
    const auto next = ui::createPixelFont(-size);
    if (!next) return;
    SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(next), FALSE);
    if (inputFont) DeleteObject(inputFont);
    inputFont = next;
    inputPixels = size;
}

void Panel::showControl(int id, Bounds box) {
    const auto r = pixels(box);
    SetWindowPos(control(id), nullptr, r.left, r.top, r.right-r.left, r.bottom-r.top,
                 SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOREDRAW);
}

void Panel::button(int id, const std::wstring &label, Bounds box, Look look, Icon icon, Icon suffix, bool enabled) {
    HWND child = control(id);
    if (!child) {
        child = add(L"BUTTON", label.c_str(), WS_TABSTOP | (look == Look::Check ? BS_AUTOCHECKBOX : BS_PUSHBUTTON), id);
        SetWindowSubclass(child, face, 1, reinterpret_cast<DWORD_PTR>(this));
    }
    buttons[id] = {box, label, look, icon, suffix};
    chrome::setTextIfChanged(child, label.c_str());
    EnableWindow(child, enabled && (!busy || id == Close));
    showControl(id, box);
}

void Panel::focus(int id) {
    initial = id;
    if (IsWindowVisible(window) && IsWindowEnabled(control(id))) SetFocus(control(id));
}

void Panel::redraw() {
    dirty = true;
    if (painting) { pendingPaint = true; return; }
    if (ready && window) RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

Panel::PaintPass::PaintPass(Panel &view) : panel(view), started(!view.painting) {
    if (started) panel.painting = true;
    else panel.pendingPaint = true;
}

Panel::PaintPass::~PaintPass() {
    if (!started) return;
    panel.painting = false;
    const bool layout = panel.pendingLayout, paint = panel.pendingPaint;
    panel.pendingLayout = panel.pendingPaint = false;
    if (layout) panel.layout();
    else if (paint && panel.ready && IsWindow(panel.window))
        RedrawWindow(panel.window, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN);
}

void Panel::releaseBuffer() {
    if (original) SelectObject(surface, original);
    if (bitmap) DeleteObject(bitmap);
    if (surface) DeleteDC(surface);
    original = nullptr; bitmap = nullptr; surface = nullptr;
}

bool Panel::render() {
    if (!ready || !original) return false;
    PaintPass pass(*this);
    if (!pass.started) return false;
    if (!dirty) return true;
    // A nested redraw must stay dirty for the next complete frame.
    dirty = false;
    if (!renderer.draw(surface, {0, 0, cx, cy}, sx(), sy(), [&](auto &target, auto &write) {
        Surface2D s(target, write);
        s.background(width, height, colors);
        draw(s);
        for (const auto &[id, b] : buttons) drawButton(s, id, b);
    })) {
        dirty = true;
        return false;
    }
    photos(surface);
    return !pendingLayout;
}

void Panel::paint(HDC dc, const RECT &) {
    if (render()) BitBlt(dc, 0, 0, cx, cy, surface, 0, 0, SRCCOPY);
}

LRESULT CALLBACK Panel::face(HWND w, UINT m, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
    auto &d = *reinterpret_cast<Panel *>(data);
    const int id = GetDlgCtrlID(w);
    if (m == WM_ERASEBKGND) return 1;
    if (m == WM_PAINT || m == WM_PRINTCLIENT) {
        PAINTSTRUCT ps{};
        HDC dc = m == WM_PAINT ? BeginPaint(w, &ps) : reinterpret_cast<HDC>(wp);
        RECT r{}; GetClientRect(w, &r);
        POINT origin{}; MapWindowPoints(w, d.window, &origin, 1);
        if (d.render()) BitBlt(dc, 0, 0, r.right, r.bottom, d.surface, origin.x, origin.y, SRCCOPY);
        if (GetFocus() == w && !(SendMessageW(w, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS)) {
            InflateRect(&r, -2, -2); DrawFocusRect(dc, &r);
        }
        if (m == WM_PAINT) EndPaint(w, &ps);
        return 0;
    }
    if (m == WM_MOUSEMOVE && d.hover != id) {
        TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, w, 0};
        TrackMouseEvent(&track);
        d.hover = id;
        d.redraw();
    }
    if (m == WM_MOUSELEAVE && d.hover == id) { d.hover = 0; d.redraw(); }
    if (m == WM_SETFOCUS || m == WM_KILLFOCUS) InvalidateRect(w, nullptr, FALSE);
    if (m == WM_ENABLE || m == BM_SETCHECK || m == BM_SETSTATE) d.dirty = true;
    return DefSubclassProc(w, m, wp, lp);
}
} // namespace kiki::gadget_app::vps_ui
