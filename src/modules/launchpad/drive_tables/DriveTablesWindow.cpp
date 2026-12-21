#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "DriveTablesWindowDetail.h"
#include "platform/windows/ApplicationIcon.h"
#include "platform/windows/WindowRedrawBatch.h"
#include "modules/workspace/shell/DialogChrome.h"

#include <utility>

namespace kiki::native::drive_tables {
namespace {

/* One window at a time: showing the tool for another game retargets it. */
State *g_open = nullptr;

template <typename T>
std::unique_ptr<T> takeResult(LPARAM lParam) {
    return std::unique_ptr<T>(reinterpret_cast<T *>(lParam));
}

}  // namespace

State::~State() {
    if (titleFont) DeleteObject(titleFont);
    if (smallFont) DeleteObject(smallFont);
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
            state->createFonts();
            state->layout();
            state->refreshGameLabel();
            state->refreshDestination();
            /* The root listing fills the folder choice and, through the
             * best match, the table list. */
            if (state->context.log) state->context.log->write(L"[drive-tables] Opening folder list.");
            state->loadRoot();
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
            tool_chrome::applyComboTheme(GetDlgItem(window, IdFolder),
                                         state->brushes.theme());
            SendMessageW(GetDlgItem(window, IdList), LB_SETITEMHEIGHT, 0,
                         tool_chrome::scaled(window, kRowHeight));
            state->layout();
            return 0;
        }
        case WM_PAINT:
            tool_chrome::paintBuffered(window, [state](HDC device, const RECT &client) {
                state->paintBrowser(device, client);
            });
            return 0;
        case WM_PRINTCLIENT: {
            RECT client{};
            GetClientRect(window, &client);
            state->paintBrowser(reinterpret_cast<HDC>(wParam), client);
            return 0;
        }
        case WM_DRAWITEM: {
            const auto *item = reinterpret_cast<const DRAWITEMSTRUCT *>(lParam);
            if (item->CtlType == ODT_COMBOBOX) {
                tool_chrome::drawComboItem(item, state->brushes.theme());
            } else if (item->CtlID == IdList) {
                state->drawRow(item);
            } else {
                dialog_chrome::drawButton(item, state->brushes.theme(), {IdPin, IdClose, 0, IdPrimary});
            }
            return TRUE;
        }
        case WM_ERASEBKGND: return 1;
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            const int id = GetDlgCtrlID(reinterpret_cast<HWND>(lParam));
            const tool_theme::Theme &theme = state->brushes.theme();
            HDC device = reinterpret_cast<HDC>(wParam);
            if (id == IdFolderNote || id == IdStatus) {
                SetTextColor(device, theme.muted);
                SetBkMode(device, TRANSPARENT);
                return reinterpret_cast<LRESULT>(state->brushes.background());
            }
            if (id == IdNotice) {
                /* Amber only for a failure; the "no match yet" and "no
                 * tables yet" notices are plain information. */
                SetTextColor(device, state->noticeWarning ? kWarningColor
                                                          : theme.text);
                SetBkMode(device, TRANSPARENT);
                return reinterpret_cast<LRESULT>(state->brushes.background());
            }
            return tool_chrome::colorChild(
                message, wParam, lParam, theme, state->brushes.background(),
                state->brushes.panel());
        }
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
            return tool_chrome::colorChild(
                message, wParam, lParam, state->brushes.theme(),
                state->brushes.background(), state->brushes.panel());
        case WM_COMMAND:
            if (LOWORD(wParam) == IdList) {
                if (HIWORD(wParam) == LBN_SELCHANGE) state->refreshActions();
                if (HIWORD(wParam) == LBN_DBLCLK) state->runPrimaryAction();
                return 0;
            }
            if (LOWORD(wParam) == IdFolder) {
                if (HIWORD(wParam) == CBN_SELCHANGE) state->folderPicked();
                return 0;
            }
            switch (LOWORD(wParam)) {
                case IdPin: state->togglePinned(); return 0;
                case IdClose:
                case IdCloseButton: PostMessageW(window, WM_CLOSE, 0, 0); return 0;
                case IdRetry: state->retryListing(); return 0;
                case IdPrimary: state->runPrimaryAction(); return 0;
                case IdOpenBrowser: state->openInBrowser(); return 0;
            }
            break;
        case kListingReady:
            state->listingReady(takeResult<ListingResult>(lParam));
            return 0;
        case kQueryVisibleSizes:
            state->sizeQueryPosted = false;
            state->queryVisibleSizes();
            return 0;
        case kSizeReady:
            state->sizeReady(takeResult<SizeResult>(lParam));
            return 0;
        case kDownloadProgress: {
            const auto bytes = takeResult<std::uint64_t>(lParam);
            if (bytes) state->downloadProgressed(*bytes);
            return 0;
        }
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
                state->setNotice(L"Cancel the download before closing.", true);
                return 0;
            }
            state->savePlacement();
            DestroyWindow(window);
            return 0;
        case WM_NCDESTROY:
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            if (state->context.log) state->context.log->write(L"[drive-tables] Window closed.");
            state->window = nullptr;
            if (g_open == state) {
                g_open = nullptr;
                delete state;
            }
            return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void showDriveTablesWindow(HWND owner, HINSTANCE instance,
                           const DriveTablesContext &context) {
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
    // Creation can send WM_NCDESTROY before returning failure. Keep the
    // unique_ptr until the HWND is valid, then transfer ownership once.
    HWND window = tool_chrome::createTopLevelWindow(
        instance, kWindowClassName, kWindowTitle, kPlacementDefaults.width,
        kPlacementDefaults.height, state.get(), false);
    if (!window) return;
    State *raw = state.release();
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

bool driveTableDownloadActive() {
    return g_open && g_open->downloading;
}

void closeDriveTablesWindow() {
    if (g_open && g_open->window) DestroyWindow(g_open->window);
}

}  // namespace kiki::native::drive_tables
