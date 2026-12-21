#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "BackglassWindowDetail.h"
#include "platform/windows/ApplicationIcon.h"
#include "platform/windows/WindowRedrawBatch.h"
#include "modules/workspace/shell/DialogChrome.h"
#include "BackglassLayout.h"
#include "TopperSource.h"
#include "TopperVideoConversion.h"

#include "platform/windows/CentralDataRoot.h"

#include <utility>

namespace kiki::native::backglass {
namespace {

void paintBrowser(const State &state, HDC dc, const RECT &client) {
    const auto &theme = state.brushes.theme();
    const HWND window = state.window;
    const auto px = [window](int n) { return tool_chrome::scaled(window, n); };
    const auto kind = state.context.kind;
    const auto subtitle = state.signInVisible ? L"Sign in to continue the selected download."
        : kind == MediaKind::Topper ? L"Browse topper releases for this table."
        : kind == MediaKind::Rom ? L"Find the PinMAME ZIP requested by this table."
        : L"Find a backglass release or install a file from your computer.";
    dialog_chrome::paintHeader(window, dc, client, theme, state.headerTitle(), subtitle, 2);
    if (state.signInVisible) {
        const auto card = signInBounds(window);
        ui_style::toolPanel(window, dc, {px(card.x), px(card.y), px(card.x + card.width), px(card.y + card.height)},
                            theme, theme.background, dialog_chrome::colors(theme).line);
    } else {
        dialog_chrome::frameField(window, dc, IdOptions, theme);
    }
    const int y = client.bottom - px(dialog_chrome::footer + 6);
    const int inset = px(dialog_chrome::inset);
    dialog_chrome::rule(dc, {inset, y, client.right - inset, y + px(1)}, theme);
}

/* One window at a time: showing the tool for another game retargets it. */
State *g_open = nullptr;

template <typename T>
std::unique_ptr<T> takeResult(LPARAM lParam) {
    return std::unique_ptr<T>(reinterpret_cast<T *>(lParam));
}

}  // namespace

State::~State() {
    progress.close();
    if (titleFont) DeleteObject(titleFont);
    if (smallFont) DeleteObject(smallFont);
    if (linkFont) DeleteObject(linkFont);
}

LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam,
                                 LPARAM lParam) {
    auto *state = reinterpret_cast<State *>(
        GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        const auto *create = reinterpret_cast<const CREATESTRUCTW *>(lParam);
        state = reinterpret_cast<State *>(create->lpCreateParams);
        SetWindowLongPtrW(window, GWLP_USERDATA,
                          reinterpret_cast<LONG_PTR>(state));
        state->window = window;
        return TRUE;
    }
    if (!state) return DefWindowProcW(window, message, wParam, lParam);
    switch (message) {
        case WM_CREATE:
            state->brushes.updateDialog(state->context.launchpadPalette);
            tool_chrome::applyFrame(window, state->brushes.theme());
            tool_chrome::addAlwaysOnTopMenuItem(window);
            state->createControls();
            state->loadFeedback();
            state->createFonts();
            state->layout();
            state->session.load();
            state->refreshInstalledStatus();
            state->refreshAccount();
            state->refreshActions();
            /* Both sources load at once: they share one list, Kiki's own
             * artwork above the spreadsheet's. applyMediaKind picks the
             * kind's library folder and starts its listing. */
            applyMediaKind(*state);
            state->loadDatabase();
            return 0;
        case WM_NCCALCSIZE:
            /* The painted header owns the caption area; WS_CAPTION stays
             * for taskbar and accessibility identity. */
            if (wParam) return 0;
            break;
        case WM_NCHITTEST:
            return tool_chrome::hitTest(window, lParam, kHeaderControls.data(),
                                        kHeaderControls.size(), {true, dialog_chrome::headerHeight});
        case WM_GETMINMAXINFO: {
            auto *limits = reinterpret_cast<MINMAXINFO *>(lParam);
            limits->ptMinTrackSize.x =
                tool_chrome::scaled(window, kPlacementDefaults.minimumWidth);
            limits->ptMinTrackSize.y =
                tool_chrome::scaled(window, kPlacementDefaults.minimumHeight);
            return 0;
        }
        case WM_SIZE:
            layoutWindowChildren(window, [&] { state->layout(); });
            return 0;
        case WM_DPICHANGED: {
            const auto *suggested = reinterpret_cast<const RECT *>(lParam);
            SetWindowPos(window, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left,
                         suggested->bottom - suggested->top,
                         SWP_NOACTIVATE | SWP_NOZORDER);
            tool_chrome::refreshChildFonts(window);
            state->createFonts();
            SendMessageW(GetDlgItem(window, IdOptions), LB_SETITEMHEIGHT, 0,
                         tool_chrome::scaled(window, kRowHeight));
            state->layout();
            return 0;
        }
        case WM_PAINT:
            tool_chrome::paintBuffered(window, [state](HDC device, const RECT &client) {
                paintBrowser(*state, device, client);
            });
            return 0;
        case WM_PRINTCLIENT: {
            RECT client{};
            GetClientRect(window, &client);
            paintBrowser(*state, reinterpret_cast<HDC>(wParam), client);
            return 0;
        }
        case WM_DRAWITEM: {
            const auto *item = reinterpret_cast<const DRAWITEMSTRUCT *>(lParam);
            if (item->CtlID == IdOptions) {
                /* Kiki's own artwork occupies the first rows. */
                if (item->itemID < state->translites.size())
                    state->drawTransliteRow(item);
                else
                    state->drawOptionRow(item);
            } else if (item->CtlID == IdOpenSpreadsheet ||
                       item->CtlID == IdShowFile) {
                state->drawLinkButton(item);
            } else if (item->CtlID == IdSignInTitle) {
                dialog_chrome::heading(*item, state->brushes.theme());
            } else if (item->CtlID == IdRemove) {
                const bool pressed = (item->itemState & ODS_SELECTED) != 0;
                const auto colors = (item->itemState & ODS_DISABLED) ? tool_theme::disabledButton() :
                    topperMode(*state) ? topperToggleColors(state->context.topperOnNow
                        ? state->context.topperOnNow() : state->context.topperOn, pressed) :
                    tool_theme::removeButton(pressed);
                tool_chrome::drawButton(item, state->brushes.theme(), colors, tool_chrome::Glyph::Label, false);
            } else {
                // Removing installed media is never the affirmative download action.
                const auto *option = item->CtlID == IdDownload ? state->selectedOption() : nullptr;
                const auto *local = item->CtlID == IdDownload ? state->selectedTranslite() : nullptr;
                const bool remove = (option && mediaAction(*state, *option) == media_installation::Action::Remove) ||
                    (local && !local->kikiTopper && mediaAction(*state, *local) == media_installation::Action::Remove);
                const int primary = state->signInVisible ? IdSignIn : remove ? 0 : IdDownload;
                dialog_chrome::drawButton(item, state->brushes.theme(), {IdPin, IdClose, 0, primary});
            }
            return TRUE;
        }
        case WM_ERASEBKGND: return 1;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            const int id = GetDlgCtrlID(reinterpret_cast<HWND>(lParam));
            if (id == IdCatalogNote || id == IdSignInNote || id == IdAccount || id == IdTopperGuide) {
                SetTextColor(reinterpret_cast<HDC>(wParam),
                             state->brushes.theme().muted);
                SetBkMode(reinterpret_cast<HDC>(wParam), TRANSPARENT);
                return reinterpret_cast<LRESULT>(state->brushes.background());
            }
            return tool_chrome::colorChild(
                message, wParam, lParam, state->brushes.theme(),
                state->brushes.background(), state->brushes.panel());
        }
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
            return tool_chrome::colorChild(
                message, wParam, lParam, state->brushes.theme(),
                state->brushes.background(), state->brushes.panel());
        case WM_TIMER:
            if (wParam == kSearchTimer) state->refreshOptions(false);
            return 0;
        case WM_COMMAND:
            if (LOWORD(wParam) == IdOptions) {
                if (HIWORD(wParam) == LBN_SELCHANGE) {
                    state->refreshAccount();
                    state->refreshActions();
                    state->refreshSelectionMessage();
                    state->requestSelectedPageDetails();
                }
                if (HIWORD(wParam) == LBN_DBLCLK) {
                    state->runSelectedAction();
                }
                return 0;
            }
            if (LOWORD(wParam) == IdSearch) {
                if (HIWORD(wParam) == EN_CHANGE) state->scheduleSearch();
                return 0;
            }
            switch (LOWORD(wParam)) {
                case IdFeedbackOpen: case IdFeedbackRate: case IdFeedbackComment:
                case IdFeedbackChoice: case IdFeedbackAll:
                    state->feedbackAction(LOWORD(wParam)); return 0;
                case IdPin: state->togglePinned(); return 0;
                case IdClose:
                case IdCloseButton: PostMessageW(window, WM_CLOSE, 0, 0); return 0;
                case IdDownload:
                    state->runSelectedAction();
                    return 0;
                case IdRetryTranslites: state->loadTranslites(); return 0;
                case IdShowAllTranslites:
                    state->showAllTranslites = !state->showAllTranslites;
                    state->refreshTranslites();
                    state->fillOptions();
                    state->refreshActions();
                    state->explainEmptyTranslites();
                    return 0;
                case IdOpenPage: state->openSelectedPage(); return 0;
                case IdOpenSpreadsheet: state->openSpreadsheet(); return 0;
                case IdRefreshSpreadsheet: state->loadDatabase(); return 0;
                case IdShowFile: state->showInstalledFileInExplorer(); return 0;
                case IdInstallFile: state->installFromFile(); return 0;
                case IdRemove: state->removeInstalledBackglass(); return 0;
                case IdTopperSettings:
                    if (state->context.openTopperSettings)
                        state->context.openTopperSettings();
                    return 0;
                case IdSignOut: state->signOut(); return 0;
                case IdSignIn: state->beginSignIn(); return 0;
                case IdSignInCancel:
                    state->pendingDownloadFileId.clear();
                    state->showSignInPanel(false);
                    return 0;
            }
            break;
        case kDatabaseReady:
            state->databaseReady(takeResult<DatabaseResult>(lParam));
            return 0;
        case kTranslitesReady:
            state->translitesReady(takeResult<TransliteListing>(lParam));
            return 0;
        case kTransliteBuilt:
            state->transliteBuilt(takeResult<TransliteBuild>(lParam));
            return 0;
        case kTopperDriveFetched:
            topperDriveFetched(*state, takeResult<TopperDriveFetch>(lParam));
            return 0;
        case kPageDetailsReady:
            state->pageDetailsReady(takeResult<PageDetails>(lParam));
            return 0;
        case kThumbnailReady: {
            const auto url = takeResult<std::wstring>(lParam);
            if (url) state->thumbnailReady(*url);
            return 0;
        }
        case kDownloadProgress: {
            const auto detail = takeResult<std::wstring>(lParam);
            if (state->progress.visible()) {
                if (wParam == static_cast<WPARAM>(-1))
                    state->progress.setIndeterminate(true);
                else
                    state->progress.setPercent(static_cast<unsigned>(wParam));
                state->progress.setStatus(
                    state->convertingVideo ? conversionTitle : downloadProgressTitle(state->context.kind),
                    detail ? *detail : std::wstring());
            }
            return 0;
        }
        case kDownloadFinished:
            state->downloadFinished(takeResult<DownloadResult>(lParam));
            return 0;
        case kTopperConversionFinished:
            topperConversionFinished(*state, takeResult<ConvertedTopper>(lParam));
            return 0;
        case kSignInFinished:
            state->signInFinished(takeResult<SignInResult>(lParam));
            return 0;
        case WM_ACTIVATE:
            if (LOWORD(wParam) != WA_INACTIVE && !state->signingIn && !state->downloading) {
                state->session.load();
                state->refreshAccount();
                state->refreshTransliteAccount();
                state->refreshInstalledStatus();
            }
            break;
        case WM_SYSCOMMAND:
            if ((wParam & 0xFFF0) == tool_chrome::kAlwaysOnTopCommand) {
                state->togglePinned();
                return 0;
            }
            break;
        case WM_CLOSE:
            if (state->downloading) {
                state->setMessage(L"Cancel the current operation before closing.");
                return 0;
            }
            state->savePlacement();
            DestroyWindow(window);
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            state->window = nullptr;
            if (g_open == state) g_open = nullptr;
            delete state;
            return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void showBackglassWindow(HWND owner, HINSTANCE instance,
                         const BackglassContext &context) {
    if (g_open && g_open->window) {
        g_open->retarget(context);
        ShowWindow(g_open->window,
                   IsIconic(g_open->window) ? SW_RESTORE : SW_SHOW);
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
    if (!RegisterClassExW(&windowClass) &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return;
    auto state = std::make_unique<State>();
    state->instance = instance;
    state->owner = owner;
    state->context = context;
    state->session = forum::Session(centralDataRoot());
    const std::wstring title = state->headerTitle();
    State *raw = state.get();
    /* The window procedure owns the state from WM_NCCREATE on and deletes
     * it in WM_NCDESTROY. */
    HWND window = tool_chrome::createTopLevelWindow(
        instance, kWindowClassName, title.c_str(), kPlacementDefaults.width,
        kPlacementDefaults.height, state.release(), false);
    if (!window) {
        delete raw;
        return;
    }
    g_open = raw;
    if (context.paths)
        tool_placement::apply(window, *context.paths, kPlacementScope,
                              kPlacementKey, kPlacementDefaults, false,
                              &raw->pinPreferenceExplicit);
    else
        tool_placement::placeDefault(window, kPlacementDefaults);
    tool_chrome::syncAlwaysOnTopMenuItem(window);
    ShowWindow(window, SW_SHOW);
    RedrawWindow(window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    SetForegroundWindow(window);
}

bool pauseBackglassForAccountManagement(HWND *windowToResume) {
    *windowToResume = nullptr;
    if (!g_open || !g_open->window) return true;
    if (g_open->signingIn || g_open->downloading) return false;
    if (IsWindowEnabled(g_open->window)) {
        *windowToResume = g_open->window;
        EnableWindow(g_open->window, FALSE);
    }
    return true;
}

void closeBackglassWindow() {
    if (g_open && g_open->window) DestroyWindow(g_open->window);
}

bool backglassWindowVisible() {
    return g_open && g_open->window && IsWindowVisible(g_open->window);
}

}  // namespace kiki::native::backglass
