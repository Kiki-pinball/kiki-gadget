#include "modules/runtime/loading/MachineLibraryNames.h"
#include "KikiGadgetOperations.h"
#include "modules/vpx/setup/VpxSetup.h"
#include "modules/workspace/shell/ToolWindowChrome.h"

namespace kiki::gadget_app {

namespace {

/* The launchpad header is taller than a tool header, so its drag band is. */
constexpr kiki::native::tool_chrome::FramePolicy kMainWindowFrame{true, 70};

}  // namespace

LRESULT mainWindowHitTest(AppState *state, WPARAM wParam,
                          LPARAM lParam) {
    HWND window = state ? state->window : nullptr;
    if (!state) return DefWindowProcW(window, WM_NCHITTEST, wParam, lParam);
    POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    ScreenToClient(window, &point);
    /* The about logo sits inside the drag band but opens the About dialog. */
    const RECT aboutLogo{
        dpiPixels(state->dpi, 17), dpiPixels(state->dpi, 14),
        dpiPixels(state->dpi, 59), dpiPixels(state->dpi, 58)};
    if (PtInRect(&aboutLogo, point)) return HTCLIENT;
    return kiki::native::tool_chrome::hitTest(window, lParam, nullptr, 0,
                                              kMainWindowFrame);
}

LRESULT mainWindowSetCursor(AppState *state, WPARAM wParam, LPARAM lParam) {
    HWND window = state ? state->window : nullptr;
    if (state && LOWORD(lParam) == HTCLIENT) {
        POINT point{};
        GetCursorPos(&point);
        ScreenToClient(window, &point);
        const RECT aboutLogo{
            dpiPixels(state->dpi, 17), dpiPixels(state->dpi, 14),
            dpiPixels(state->dpi, 59), dpiPixels(state->dpi, 58)};
        if (PtInRect(&aboutLogo, point)) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
    }
    return DefWindowProcW(window, WM_SETCURSOR, wParam, lParam);
}

bool handleMainWindowLogoClick(AppState *state, LPARAM lParam) {
    if (!state) return false;
    POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
    const RECT aboutLogo{
        dpiPixels(state->dpi, 17), dpiPixels(state->dpi, 14),
        dpiPixels(state->dpi, 59), dpiPixels(state->dpi, 58)};
    if (!PtInRect(&aboutLogo, point)) return false;
    /* The About page digests the libraries setup actually points at, so it
     * reports what is on disk rather than which package was offered. */
    kiki::native::about::InstalledComponents installed;
    installed.runtimeLibrary = state->probe.ready
        ? state->probe.path
        : state->setupSelections.selectedRuntimeLibrary;
    if (!state->setupSelections.selectedVpxExecutable.empty()) {
        const auto directory = kiki::native::vpxsetup::pluginDirectory(
            state->setupSelections.selectedVpxExecutable);
        if (!directory.empty())
            installed.pluginLibrary = kiki::native::machine_libraries::pluginPath(directory).wstring();
    }
    kiki::native::about::show(state->window, versionText(), installed,
                              dialogTheme(state));
    return true;
}

}  // namespace kiki::gadget_app
