#pragma once
#include <windows.h>

namespace kiki::native {

// Coordinate a shell layout/visibility transaction. A hidden window must stay
// hidden: WM_SETREDRAW(TRUE) would otherwise add WS_VISIBLE to it. Native
// controls that retain WS_VISIBLE while suspended pass their own redraw state.
class WindowRedrawBatch {
public:
    explicit WindowRedrawBatch(HWND window, bool redrawEnabled = true, UINT extraFlags = 0)
        : window_(window), extraFlags_(extraFlags),
          resumeRedraw_(redrawEnabled && (GetWindowLongPtrW(window, GWL_STYLE) & WS_VISIBLE) != 0) {
        if (resumeRedraw_) SendMessageW(window_, WM_SETREDRAW, FALSE, 0);
    }
    ~WindowRedrawBatch() {
        if (resumeRedraw_) {
            SendMessageW(window_, WM_SETREDRAW, TRUE, 0);
            RedrawWindow(window_, nullptr, nullptr, RDW_INVALIDATE | RDW_ALLCHILDREN | extraFlags_);
        }
    }
    WindowRedrawBatch(const WindowRedrawBatch &) = delete;
    WindowRedrawBatch &operator=(const WindowRedrawBatch &) = delete;
private:
    HWND window_;
    UINT extraFlags_;
    bool resumeRedraw_;
};

// WM_SIZE also runs during creation, restoration and nested DPI changes.
// Run layout in all cases, but only resume drawing if it was enabled here.
template <class Layout>
void layoutWindowChildren(HWND window, const Layout &layout) {
    const WindowRedrawBatch redraw(window, true, RDW_NOERASE);
    layout();
}

} // namespace kiki::native
