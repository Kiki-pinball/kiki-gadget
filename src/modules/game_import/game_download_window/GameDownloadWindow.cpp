#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "GameDownloadWindowDetail.h"
#include "platform/windows/ApplicationIcon.h"
#include "platform/windows/WindowRedrawBatch.h"
#include "modules/workspace/shell/DialogChrome.h"
#include "modules/download_accounts/GoogleDriveAccount.h"
#include "platform/windows/CentralDataRoot.h"

#include <utility>

namespace kiki::native::game_download_window {
namespace {

/* One window at a time: showing the tool again retargets it. */
State *g_open = nullptr;

template <typename T> std::unique_ptr<T> takeResult(LPARAM lParam) {
    return std::unique_ptr<T>(reinterpret_cast<T *>(lParam));
}

} // namespace

State::~State() {
    if (titleFont) {
        DeleteObject(titleFont);
    }
    if (smallFont) {
        DeleteObject(smallFont);
    }
}

LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    auto *state = reinterpret_cast<State *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto *create = reinterpret_cast<const CREATESTRUCTW *>(lParam);
        state = reinterpret_cast<State *>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
        state->window = window;
        return TRUE;
    }
    if (!state) {
        return DefWindowProcW(window, message, wParam, lParam);
    }
    switch (message) {
        case WM_CREATE:
            state->brushes.updateDialog(state->context.launchpadPalette);
            tool_chrome::applyFrame(window, state->brushes.theme());
            tool_chrome::addAlwaysOnTopMenuItem(window);
            state->createControls();
            state->createFonts();
            state->layout();
            state->refreshFilters();
            state->refreshCatalogNote();
            state->refreshDestination();
            if (state->context.paths) {
                state->releases = stern_manifest::cachedSdCards(state->context.paths->cacheDirectory);
            }
            state->probeRuntimeProfiles();
            state->checkDownloadGrants();
            /* Refresh the publisher catalog on every window open, not only
             * when Check Stern is pressed. The embedded rows remain the
             * offline fallback while this asynchronous request is pending. */
            state->checkSternManifest();
            return 0;
        case WM_TIMER:
            if (wParam == 741) {
                state->downloadGrantsArrived();
                return 0;
            }
            break;
        case WM_ACTIVATE:
            if (LOWORD(wParam) != WA_INACTIVE) {
                const auto account = google_drive::Session(centralDataRoot()).account();
                if (account.name != state->downloadAccount || account.signedIn != state->downloadSignedIn) {
                    state->checkDownloadGrants(true);
                }
            }
            break;
        case WM_NCCALCSIZE:
            /* The painted header owns the caption area; WS_CAPTION stays
             * for taskbar and accessibility identity. */
            if (wParam) {
                return 0;
            }
            break;
        case WM_NCHITTEST:
            return tool_chrome::hitTest(window, lParam, kHeaderControls.data(), kHeaderControls.size(),
                                        {true, dialog_chrome::headerHeight});
        case WM_GETMINMAXINFO: {
            auto *limits = reinterpret_cast<MINMAXINFO *>(lParam);
            limits->ptMinTrackSize.x = tool_chrome::scaled(window, kPlacementDefaults.minimumWidth);
            limits->ptMinTrackSize.y = tool_chrome::scaled(window, kPlacementDefaults.minimumHeight);
            return 0;
        }
        case WM_SIZE:
            layoutWindowChildren(window, [&] { state->layout(); });
            return 0;
        case WM_DPICHANGED: {
            const auto *suggested = reinterpret_cast<const RECT *>(lParam);
            SetWindowPos(window, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                         suggested->bottom - suggested->top, SWP_NOACTIVATE | SWP_NOZORDER);
            tool_chrome::refreshChildFonts(window);
            state->createFonts();
            SendMessageW(GetDlgItem(window, IdList), LB_SETITEMHEIGHT, 0,
                         tool_chrome::scaled(window, kRowHeight));
            state->layout();
            return 0;
        }
        case WM_PAINT:
            tool_chrome::paintBuffered(
                window, [state](HDC device, const RECT &client) { state->paintBrowser(device, client); });
            return 0;
        case WM_PRINTCLIENT: {
            RECT client{};
            GetClientRect(window, &client);
            state->paintBrowser(reinterpret_cast<HDC>(wParam), client);
            return 0;
        }
        case WM_DRAWITEM: {
            const auto *item = reinterpret_cast<const DRAWITEMSTRUCT *>(lParam);
            if (item->CtlID == IdList) {
                state->drawRow(item);
            } else {
                dialog_chrome::drawButton(item, state->brushes.theme(), {IdPin, IdClose, 0, IdPrimary});
            }
            return TRUE;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            const int id = GetDlgCtrlID(reinterpret_cast<HWND>(lParam));
            const tool_theme::Theme &theme = state->brushes.theme();
            HDC device = reinterpret_cast<HDC>(wParam);
            if (id == IdCatalogNote || id == IdDestination || id == IdStatus) {
                SetTextColor(device, theme.muted);
                SetBkMode(device, TRANSPARENT);
                return reinterpret_cast<LRESULT>(state->brushes.background());
            }
            if (id == IdNotice) {
                /* Amber for a warning the old consent dialogs would have
                 * raised; otherwise plain text. */
                COLORREF noticeColor;
                if (state->noticeWarning) {
                    noticeColor = kWarningColor;
                } else {
                    noticeColor = theme.text;
                }
                SetTextColor(device, noticeColor);
                SetBkMode(device, TRANSPARENT);
                return reinterpret_cast<LRESULT>(state->brushes.background());
            }
            return tool_chrome::colorChild(message, wParam, lParam, theme, state->brushes.background(),
                                           state->brushes.panel());
        }
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
            return tool_chrome::colorChild(message, wParam, lParam, state->brushes.theme(),
                                           state->brushes.background(), state->brushes.panel());
        case WM_COMMAND:
            if (LOWORD(wParam) == IdList) {
                if (HIWORD(wParam) == LBN_SELCHANGE) {
                    state->refreshSelection();
                }
                if (HIWORD(wParam) == LBN_DBLCLK) {
                    state->runPrimaryAction();
                }
                return 0;
            }
            if (LOWORD(wParam) == IdSearch) {
                if (HIWORD(wParam) == EN_CHANGE) {
                    state->refreshRows();
                }
                return 0;
            }
            switch (LOWORD(wParam)) {
                case IdPin:
                    state->togglePinned();
                    return 0;
                case IdClose:
                case IdCloseButton:
                    PostMessageW(window, WM_CLOSE, 0, 0);
                    return 0;
                case IdPlatformFilter:
                    if (HIWORD(wParam) == CBN_SELCHANGE && !state->downloading && !state->checkingStern &&
                        state->context.matchingGameDirectory.empty() && state->context.updateGameId.empty()) {
                        const auto selected =
                            SendMessageW(reinterpret_cast<HWND>(lParam), CB_GETCURSEL, 0, 0);
                        if (selected != CB_ERR) {
                            const auto platform =
                                SendMessageW(reinterpret_cast<HWND>(lParam), CB_GETITEMDATA, selected, 0);
                            if (platform == CB_ERR) {
                                return 0;
                            }
                            state->platformFilter = static_cast<game_download::PlatformFilter>(platform);
                            state->refreshFilters();
                            state->refreshCatalogNote();
                            state->refreshRows();
                        }
                    }
                    return 0;
                case IdEditionFilter:
                    if (HIWORD(wParam) == CBN_SELCHANGE) {
                        state->editionFilter = static_cast<game_download::EditionFilter>(
                            SendMessageW(reinterpret_cast<HWND>(lParam), CB_GETCURSEL, 0, 0));
                        state->refreshRows();
                    }
                    return 0;
                case IdUseKikiDrive:
                    if (HIWORD(wParam) == BN_CLICKED) {
                        state->setUseKikiDrive(SendMessageW(GetDlgItem(window, IdUseKikiDrive), BM_GETCHECK,
                                                            0, 0) == BST_CHECKED);
                    }
                    return 0;
                case IdRefreshCatalog:
                    state->checkSelectedPublisher();
                    return 0;
                case IdPrimary:
                    state->runPrimaryAction();
                    return 0;
                case IdOpenFolder:
                    state->openDownloadsFolder();
                    return 0;
            }
            break;
        case kChoicesReady:
            state->choicesArrived(takeResult<ProbeResult>(lParam));
            return 0;
        case kSternManifestReady:
            state->sternManifestArrived(takeResult<SternManifestResult>(lParam));
            return 0;
        case kDownloadProgress: {
            const auto bytes = takeResult<std::uint64_t>(lParam);
            if (bytes) {
                state->downloadProgressed(*bytes);
            }
            return 0;
        }
        case kRomSetProgress:
            if (state->downloading && state->downloadCancel && !state->downloadCancel->load()) {
                std::wstring progressText;
                if (wParam > 100) {
                    progressText = L"Verifying the ROM set download...";
                } else {
                    progressText = L"Preparing the ROM set... " + std::to_wstring(wParam) + L"%";
                }
                state->setStatus(progressText);
            }
            return 0;
        case kDownloadFinished:
            state->downloadFinished(takeResult<DownloadResult>(lParam));
            return 0;
        case WM_SYSCOMMAND:
            if ((wParam & 0xFFF0) == tool_chrome::kAlwaysOnTopCommand) {
                state->togglePinned();
                return 0;
            }
            break;
        case WM_CLOSE:
            if (state->downloading) {
                state->setNotice({L"Cancel the download before closing.", true});
                return 0;
            }
            state->grantLookup.cancel();
            KillTimer(window, 741);
            state->savePlacement();
            DestroyWindow(window);
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            state->window = nullptr;
            if (g_open == state) {
                g_open = nullptr;
            }
            delete state;
            return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void showGameDownloadWindow(HWND owner, HINSTANCE instance, const GameDownloadContext &context) {
    if (g_open && g_open->window) {
        // A transfer belongs to the request that started it; never hand its
        // completed archive to a different game's conversion callback.
        if (!g_open->downloading) {
            g_open->retarget(context);
        }
        int showMode;
        if (IsIconic(g_open->window)) {
            showMode = SW_RESTORE;
        } else {
            showMode = SW_SHOW;
        }
        ShowWindow(g_open->window, showMode);
        SetForegroundWindow(g_open->window);
        return;
    }
    WNDCLASSEXW windowClass{};
    windowClass.cbSize = sizeof(windowClass);
    windowClass.lpfnWndProc = windowProcedure;
    windowClass.hInstance = instance;
    windowClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    windowClass.hIcon = kiki::native::applicationIcon(instance);
    windowClass.lpszClassName = kWindowClassName;
    if (!RegisterClassExW(&windowClass) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        return;
    }
    auto state = std::make_unique<State>();
    state->instance = instance;
    state->owner = owner;
    state->context = context;
    state->platformFilter = updatePlatform(context.updateGameId);
    state->preferKikiDrive = false;
    State *raw = state.get();
    /* The window procedure owns the state from WM_NCCREATE on and deletes
     * it in WM_NCDESTROY. */
    HWND window =
        tool_chrome::createTopLevelWindow(instance, kWindowClassName, kWindowTitle, kPlacementDefaults.width,
                                          kPlacementDefaults.height, state.release(), false);
    if (!window) {
        delete raw;
        return;
    }
    g_open = raw;
    if (context.paths) {
        tool_placement::apply(window, *context.paths, kPlacementScope, kPlacementKey, kPlacementDefaults,
                              false, &raw->pinPreferenceExplicit);
    } else {
        tool_placement::placeDefault(window, kPlacementDefaults);
    }
    tool_chrome::syncAlwaysOnTopMenuItem(window);
    ShowWindow(window, SW_SHOW);
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    SetForegroundWindow(window);
    SetFocus(GetDlgItem(window, IdSearch));
}

bool sternDownloadInProgress() {
    return g_open && g_open->downloading;
}

void refreshSharedDownloads() {
    if (g_open && g_open->window) {
        g_open->checkDownloadGrants(true);
    }
}

void cancelGameDownloadForShutdown() {
    if (!g_open || !g_open->window) {
        return;
    }
    /* WM_CLOSE would refuse while a transfer runs; at shutdown the partial
     * file is kept for a later resume and the window goes down with the
     * app. Destroying it deletes the state, whose worker pool cancels and
     * joins the transfer thread. */
    g_open->workers.cancelAll();
    g_open->savePlacement();
    DestroyWindow(g_open->window);
}

} // namespace kiki::native::game_download_window
