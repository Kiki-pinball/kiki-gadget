#include "KikiGadgetOperations.h"
#include "platform/windows/PopupMenu.h"
#include "UpdatePreviewWindow.h"
#include "modules/workspace/shell/ToolWindowChrome.h"
#include "platform/windows/style/SemanticColors.h"
#include "platform/windows/SingleInstance.h"
#include "platform/windows/BufferedOwnerDraw.h"

namespace ui_style = kiki::native::ui_style;

namespace kiki::gadget_app {

LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam,
                                 LPARAM lParam) {
    auto *state = reinterpret_cast<AppState *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto *creation =
            reinterpret_cast<const CREATESTRUCTW *>(lParam);
        state = reinterpret_cast<AppState *>(creation->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(state));
        state->window = window;
        return TRUE;
    }
    if (message == native::single_instance::activationMessage()) {
        if (state) restoreMainWindowFromTray(state);
        return 0;
    }
    if (handleMainWindowAsyncMessage(state, message, lParam)) return 0;

    switch (message) {
        case WM_NCCALCSIZE:
            /* Keep WS_CAPTION's OS-level window identity without reserving a
             * stock title bar. The custom shell owns the full client area. */
            if (wParam) return 0;
            break;
        case WM_NCHITTEST:
            return mainWindowHitTest(state, wParam, lParam);
        case WM_SETCURSOR:
            return mainWindowSetCursor(state, wParam, lParam);
        case WM_LBUTTONUP:
            if (state && state->setupReady() && handleMainWindowLogoClick(state, lParam)) return 0;
            break;
        case WM_CREATE:
            createMainWindow(state);
            native::tool_chrome::rememberTheme(window,native::tool_theme::forPalette(state->workbench.launchpadPalette));
            update_preview::advanceReminders(state->paths.configDirectory);
            return 0;
        case WM_GETMINMAXINFO: {
            auto *limits = reinterpret_cast<MINMAXINFO *>(lParam);
            const UINT dpi = state ? state->dpi : GetDpiForWindow(window);
            limits->ptMinTrackSize.x = dpiPixels(dpi, 640);
            RECT client{}; GetClientRect(window, &client);
            const int logicalWidth = dpiLogical(dpi, client.right);
            limits->ptMinTrackSize.y = dpiPixels(dpi, logicalWidth < 900 ? 800 : 640);
            return 0;
        }
        case WM_DPICHANGED:
            if (state) {
                state->dpi = HIWORD(wParam);
                const auto *suggested =
                    reinterpret_cast<const RECT *>(lParam);
                SetWindowPos(window, nullptr, suggested->left, suggested->top,
                             suggested->right - suggested->left,
                             suggested->bottom - suggested->top,
                             SWP_NOACTIVATE | SWP_NOZORDER);
                createFonts(state);
                layoutControls(state);
                releaseRenderTarget(state);
                RedrawWindow(window, nullptr, nullptr,
                             RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
            }
            return 0;
        case WM_SIZE:
            if (state) {
                layoutControls(state);
                SetWindowTextW(
                    GetDlgItem(window, IdSimpleWindowMaximize),
                    IsZoomed(window) ? L"\u2750" : L"\u25a1");
                if (state->renderTarget)
                    state->renderTarget->Resize(D2D1::SizeU(
                        std::max<UINT>(1, LOWORD(lParam)),
                        std::max<UINT>(1, HIWORD(lParam))));
                RedrawWindow(window, nullptr, nullptr,
                             RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
            }
            return 0;
        case WM_SYSCOMMAND:
            if ((wParam & 0xfff0) == SC_CLOSE && state) {
                userCloseMainWindow(state);
                return 0;
            }
            if ((wParam & 0xfff0) == SC_MINIMIZE && state) {
                minimizeMainWindow(state);
                return 0;
            }
            break;
        case kTrayIconMessage:
            // Once a close is accepted no menu opens, so none can start work.
            if (state && state->closeDeadline && (LOWORD(lParam) == WM_CONTEXTMENU || LOWORD(lParam) == WM_RBUTTONUP))
                return 0;
            if (state && (LOWORD(lParam) == WM_CONTEXTMENU ||
                          LOWORD(lParam) == WM_RBUTTONUP)) {
                showMainWindowTrayMenu(state);
                return 0;
            }
            if (state && (LOWORD(lParam) == NIN_SELECT ||
                          LOWORD(lParam) == NIN_KEYSELECT ||
                          LOWORD(lParam) == WM_LBUTTONUP ||
                          LOWORD(lParam) == WM_LBUTTONDBLCLK)) {
                restoreMainWindowFromTray(state);
                return 0;
            }
            break;
        case WM_CONTEXTMENU: {
            // Every context menu of the main window is dispatched here; none opens while closing.
            if (state && state->closeDeadline) return 0;
            const auto source = reinterpret_cast<HWND>(wParam);
            if (state && source && source == GetDlgItem(window, IdSimpleUpdate)) {
                if (!state->startupLoading && !state->checklistOpen) showUpdateTools(state);
                return 0;
            }
            if (state && (source == GetDlgItem(window, IdSimpleDisplayScaling) ||
                          source == GetDlgItem(window, IdSimpleDisplayOrientation))) {
                configureDisplayBinding(state, source == GetDlgItem(window, IdSimpleDisplayScaling) ? 6 : 7);
                return 0;
            }
            if (state && source == GetDlgItem(window, IdSimpleAddGameCard)) {
                // The hero card and the matching library tile expose the same actions.
                return SendDlgItemMessageW(window, IdSimpleTableList, WM_CONTEXTMENU, wParam, MAKELPARAM(-1,-1));
            }
            if (!state || !state->sharedAccess || !selectedSimpleTable(state) ||
                (source != GetDlgItem(window, kMaintainDriveTables) && source != GetDlgItem(window, kMaintainGameUpdates) &&
                 source != GetDlgItem(window, IdSimpleAddGameCard))) break;
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (point.x == -1 && point.y == -1) {
                RECT anchor{}; GetWindowRect(source, &anchor); point = {anchor.left, anchor.bottom};
            }
            HMENU menu = CreatePopupMenu();
            if (!menu) return 0;
            appendTableUpdateNotificationsMenu(state, menu);
            const int action = kiki::native::PopupMenu(
                window, menu, state->workbench.launchpadPalette).choose(point);
            if (action) handleMaintenanceCommand(state, action);
            return 0;
        }
        case WM_PAINT:
            paintShell(state);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_DRAWITEM: {
            const auto *item =
                reinterpret_cast<const DRAWITEMSTRUCT *>(lParam);
            if (item->CtlID == IdSimpleAddGameCard)
                native::drawBufferedItem(item, drawGameCard);
            else if (item->CtlID == IdSimpleTableList)
                drawTableItem(item);
            else
                native::drawBufferedItem(item, drawButton);
            return TRUE;
        }
        case WM_MEASUREITEM:
            if (reinterpret_cast<const MEASUREITEMSTRUCT *>(lParam)->CtlID ==
                IdSimpleTableList) {
                reinterpret_cast<MEASUREITEMSTRUCT *>(lParam)->itemHeight =
                    dpiPixels(state ? state->dpi : 96, 88);
                return TRUE;
            }
            return DefWindowProcW(window, message, wParam, lParam);
        case WM_CTLCOLORSTATIC: {
            HDC device = reinterpret_cast<HDC>(wParam);
            SetTextColor(device, highContrastEnabled()
                                     ? GetSysColor(COLOR_WINDOWTEXT)
                                     : ui_style::color::subdued);
            SetBkColor(device, highContrastEnabled()
                                   ? GetSysColor(COLOR_WINDOW)
                                   : ui_style::color::background);
            SetBkMode(device, TRANSPARENT);
            return reinterpret_cast<LRESULT>(
                state ? state->simpleBrush : GetStockObject(NULL_BRUSH));
        }
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            HDC device = reinterpret_cast<HDC>(wParam);
            SetTextColor(device, highContrastEnabled()
                                     ? GetSysColor(COLOR_WINDOWTEXT)
                                     : ui_style::color::fieldText);
            SetBkColor(device, highContrastEnabled()
                                   ? GetSysColor(COLOR_WINDOW)
                                   : ui_style::color::field);
            return reinterpret_cast<LRESULT>(state->editBrush);
        }
        case WM_ACTIVATE:
            if (state && LOWORD(wParam) != WA_INACTIVE && state->launchpadPage == LaunchpadPage::Insider)
                state->achievements.refreshPlayers();
            /* A launchpad button press activates this window first, so the
             * Toolkit press rule needs the window that was in front before. */
            if (state && LOWORD(wParam) != WA_INACTIVE)
                state->workspaceWindows.noteActivated(
                    reinterpret_cast<HWND>(lParam));
            break;
        case WM_ACTIVATEAPP:
            // Returning from Explorer can mean a table was copied. Throttle this
            // hint; Refresh game checks one folder immediately when requested.
            if (wParam && state && !state->startupLoading && !state->checkingNewerTable && !state->romStart.busy() && !(state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy()) &&
                IsWindowEnabled(window) && !state->runtime->running() &&
                !state->remoteSession.running() && !state->managedVpxProcess &&
                !state->vpxSetupRunning.load() && !state->libraryRefresh.busy() &&
                state->workbench.newerTablePreference != L"never" &&
                state->libraryRefreshSchedule.due(GetTickCount64()))
                refreshSimpleTables(state);
            if (wParam && state && !state->startupLoading && state->setupSelections.vpxWasSelected() &&
                !state->vpxSetupRunning.load()) {
                HWND button = GetDlgItem(window, IdSimpleGuidedSetup);
                const bool shownAvailable =
                    GetWindowLongPtrW(button, GWLP_USERDATA) != 0;
                if (button && !state->openedLibrary && shownAvailable != !findVpxExecutable(state).empty())
                    refreshVpxStatus(state);
            }
            return 0;
        case WM_SETTINGCHANGE:
            if (state) {
                createThemeBrushes(state);
                releaseRenderTarget(state);
                InvalidateRect(window, nullptr, TRUE);
                for (const PageControl &control : state->pageControls)
                    InvalidateRect(control.window, nullptr, TRUE);
            }
            return 0;
        case WM_COMMAND: {
            if (state->checklistOpen) return 0;
            const int id = LOWORD(wParam);
            // Once a close is accepted, no command opens a dialog or starts work.
            if (state->closeDeadline && id != IdSimpleWindowClose && id != IdSimpleWindowMinimize &&
                id != IdSimpleWindowMaximize) return 0;
            // Cancelling a pending game start is the one action the busy guard below must let through.
            if (id == IdSimpleRunRom && cancelSystemStart(state)) return 0;
            if ((state->romStart.busy() || (state->vpxSaveSnapshot.busy() || state->vpxLaunchPreparation.busy())) && id != IdSimpleWindowClose &&
                id != IdSimpleWindowMinimize && id != IdSimpleWindowMaximize) return 0;
            if (state->startupLoading && id != IdSimpleWindowClose &&
                id != IdSimpleWindowMinimize && id != IdSimpleWindowMaximize)
                return 0;
            if (!state->libraryAvailable() && id != IdOpenLibrary && id != kToggleUpdateNotifications && id != IdSimpleUpdate && id != IdSimpleGuidedSetup &&
                id != IdSimpleTroubleshooting && id != kTroubleOpenLog &&
                id != kTroubleOpenData && id != kTroubleClearData &&
                id != kTroubleDownloadAccounts && id != IdSimpleWindowClose &&
                id != IdSimpleWindowMinimize && id != IdSimpleWindowMaximize)
                return 0;
            if (isMaintenanceCommand(id))
                handleMaintenanceCommand(state, id);
            else if (isLaunchpadCommand(id))
                handleLaunchpadCommand(state, id);
            else
                handleGameCommand(state, id, wParam);
            return 0;
        }
        case WM_TIMER:
            if (wParam == update_preview::PulseTimer) {
                if (!hasAvailableUpdates(state)) KillTimer(window,wParam);
                else if (IsWindowVisible(window) && !IsIconic(window))
                    if (auto button=GetDlgItem(window,IdSimpleUpdate)) InvalidateRect(button,nullptr,FALSE);
                return 0;
            }
            serviceMainWindowTimer(state, wParam);
            return 0;
        case WM_INPUT:
            if (state) {
                const auto input = state->inputMonitor.read(reinterpret_cast<HRAWINPUT>(lParam));
                if (input) handleBindingInput(state, *input);
            }
            // Windows requires foreground raw-input cleanup through DefWindowProc.
            return DefWindowProcW(window, message, wParam, lParam);
        case kLoginKeyMessage:
            runBindingAction(state, static_cast<size_t>(wParam));
            return 0;
        case WM_CLOSE:
            // The checklist may veto a close only before it is accepted.
            if (state->checklistOpen && !state->closeAccepted) return 0;
            closeMainWindow(state);
            return 0;
        case WM_DESTROY:
            destroyMainWindow(state);
            return 0;
        default:
            return DefWindowProcW(window, message, wParam, lParam);
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace kiki::gadget_app
