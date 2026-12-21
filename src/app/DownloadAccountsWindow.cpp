#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "KikiGadgetOperations.h"
#include "PrivateLibraryDialog.h"
#include "modules/download_accounts/AccountForm.h"
#include "UpdatePreviewWindow.h"
#include "modules/download_accounts/SharedLibraryAccess.h"
#include "modules/game_import/stern_download_window/SternDownloadWindow.h"
#include "modules/runtime/packages/NativeBackendUpdate.h"
#include "platform/windows/style/ControlSurface.h"
#include "modules/launchpad/drive_tables/DriveTablesWindow.h"
#include "platform/windows/DpiScaling.h"
#include "modules/download_accounts/GoogleDriveAccount.h"
#include <commdlg.h>
#include <shellapi.h>
#include "modules/launchpad/backglass/ForumSession.h"
#include "modules/launchpad/backglass/BackglassWindow.h"
#include "modules/workspace/shell/DialogChrome.h"
#include "modules/workspace/shell/ToolWorkerPool.h"
#include "platform/windows/CentralDataRoot.h"
#include "platform/windows/dialogs/OwnedDialog.h"

namespace kiki::gadget_app {
namespace {

namespace chrome = native::tool_chrome;
namespace dialog = native::dialog_chrome;
namespace vpu = native::forum;
constexpr wchar_t kAccountsClass[] = L"KikiDownloadAccounts";
enum { IdAccountStatus = 7300, IdNameLabel, IdName, IdPasswordLabel,
       IdPassword, IdNote, IdResult, IdSignIn, IdRemove, IdClose,
       IdGoogleStatus, IdGoogleNote, IdGoogleSignIn, IdGoogleRemove, IdForumProvider, IdRetry, IdCancelSignIn };
constexpr UINT kSignInFinished = WM_APP + 0x380;
constexpr chrome::HeaderButtons kButtons{0, IdClose, 0, IdSignIn};

struct SignInResult {
    bool ok = false;
    bool notInvited = false, needsSignIn = false, cancelled = false, checking = false;
    bool removed = false, catalogReady = false;
    std::wstring previousEmail;
    std::wstring error;
};

struct PausedBackglass {
    HWND window = nullptr;
    ~PausedBackglass() { if (window && IsWindow(window)) EnableWindow(window, TRUE); }
};

struct AccountContext {
    AppState *app = nullptr;
    HWND window = nullptr;
    chrome::ThemeBrushes brushes;
    vpu::Session session{native::centralDataRoot()};
    bool signingIn = false;
    bool library = false;
    private_library::State access = private_library::State::SignedOut;
    private_library::State beforeRequest = private_library::State::SignedOut;
    bool cancelRequested = false;
    bool embedded = false;
    bool heapOwned = false;
    HWND closeParentWhenIdle = nullptr;
    HWND pausedBackglass = nullptr;
    native::google_drive::Session google{native::centralDataRoot()};
    native::tool_workers::WorkerPool workers;
    ~AccountContext() {
        if (pausedBackglass && IsWindow(pausedBackglass)) EnableWindow(pausedBackglass, TRUE);
    }
};

std::wstring textOf(HWND control) {
    const int length = GetWindowTextLengthW(control);
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(control, text.data(), length + 1);
    text.resize(length);
    return text;
}

void refreshAccount(AccountContext &context) {
    context.session.load();
    const std::wstring site = vpu::providerName(context.session.provider());
    const auto status = context.session.signedIn()
        ? site + L" saved account: " + context.session.accountName()
        : site + L": no saved sign-in";
    SetDlgItemTextW(context.window, IdAccountStatus, status.c_str());
    InvalidateRect(GetDlgItem(context.window, IdAccountStatus), nullptr, FALSE);
    SetWindowTextW(GetDlgItem(context.window, IdName), context.session.accountName().c_str());
    EnableWindow(GetDlgItem(context.window, IdRemove), !context.signingIn && context.session.signedIn());
}

// Both hosts use the same field widths and spacing. Keep the form readable
// on a maximized Options page, with space for inline results and errors.
constexpr int accountWidth = 700;
constexpr int accountFooter = 274;
constexpr int googleFooter = 184;

void layoutAccounts(AccountContext &context) {
    const HWND window = context.window;
    RECT client{};
    GetClientRect(window, &client);
    const UINT dpi = native::dpi_scaling::forWindow(window);
    const int width = std::min(accountWidth, native::dpi_scaling::logical(dpi, client.right));
    const int top = context.embedded ? 0 : dialog::headerHeight;
    constexpr int margin = dialog::inset;
    constexpr int height = dialog::actionHeight;
    const int right = width - margin;
    const auto place = [&](int id, int x, int y, int w, int h) {
        native::dpi_scaling::place(GetDlgItem(window, id), dpi, {x, top + y, std::max(1, w), h}, true);
    };
    if (context.library) {
        place(IdGoogleStatus, margin, 18, right - margin, 36);
        place(IdGoogleNote, margin, 66, right - margin, 54);
        place(IdResult, margin, 122, right - margin, 48);
        // Sign-in and cancellation are mutually exclusive. The retry and
        // sign-out buttons keep their positions while an access check runs.
        place(IdGoogleSignIn, margin, googleFooter, 196, height);
        place(IdCancelSignIn, margin, googleFooter, 120, height);
        place(IdGoogleRemove, margin + 208, googleFooter, 110, height);
        place(IdRetry, margin + 330, googleFooter, 104, height);
    } else {
        if (!context.embedded) dialog::layoutCaption(window, {IdClose});
        place(IdForumProvider, margin, 20, 176, 200);
        place(IdAccountStatus, margin + 192, 20, right - margin - 192, 38);
        native::account_form::layout(window, {IdNameLabel, IdName, IdPasswordLabel, IdPassword, IdNote},
                                     margin, top + 84, right - margin);
        place(IdResult, margin, 226, right - margin, 44);
        place(IdRemove, margin, accountFooter, 196, height);
        place(IdSignIn, right - 132, accountFooter, 132, height);
    }
    InvalidateRect(window, nullptr, FALSE);
}

void paintAccounts(AccountContext &context, HDC dc, const RECT &client) {
    const auto &theme = context.brushes.theme();
    const auto px = [&](int n) { return chrome::scaled(context.window, n); };
    if (context.embedded) {
        FillRect(dc, &client, context.brushes.background());
        const int bottom = (context.library ? googleFooter : accountFooter) + dialog::footer;
        const RECT card{0, 0, std::min<LONG>(client.right, px(accountWidth)), px(bottom)};
        native::ui_style::toolPanel(context.window, dc, card, theme, theme.background, dialog::colors(theme).line);
    } else {
        dialog::paintHeader(context.window, dc, client, theme, L"Download accounts",
                            L"Manage the forum accounts you use to download files.");
    }
    if (!context.library) {
        const int y = px((context.embedded ? 0 : dialog::headerHeight) + 70);
        dialog::rule(dc, {px(dialog::inset), y, std::min<LONG>(client.right, px(accountWidth)) - px(dialog::inset),
                          y + px(1)}, theme);
    }
}

void createAccountsControls(AccountContext &context) {
    auto add = [&](const wchar_t *kind, const wchar_t *text, DWORD style, int id) {
        return chrome::addChild(context.window, GetModuleHandleW(nullptr), kind, text, style, id);
    };
    if (context.library) {
        add(L"STATIC", L"", SS_OWNERDRAW | SS_NOPREFIX, IdGoogleStatus);
        add(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, IdGoogleNote);
        add(L"BUTTON", private_library::signIn, WS_TABSTOP, IdGoogleSignIn);
        add(L"BUTTON", L"Sign out", WS_TABSTOP, IdGoogleRemove);
        add(L"BUTTON", L"Retry", WS_TABSTOP, IdRetry);
        add(L"BUTTON", L"Cancel", WS_TABSTOP, IdCancelSignIn);
        add(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, IdResult);
        layoutAccounts(context);
        return;
    }
    add(L"BUTTON", L"Close", BS_PUSHBUTTON | WS_TABSTOP, IdClose);
    HWND provider = add(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, IdForumProvider);
    SendMessageW(provider, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"VPUniverse"));
    SendMessageW(provider, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"VPForums"));
    SendMessageW(provider, CB_SETCURSEL, 0, 0);
    add(L"STATIC", L"", SS_OWNERDRAW | SS_NOPREFIX, IdAccountStatus);
    add(L"STATIC", L"Name or email", SS_LEFT | SS_CENTERIMAGE, IdNameLabel);
    add(L"EDIT", L"", ES_AUTOHSCROLL | WS_BORDER | WS_TABSTOP, IdName);
    add(L"STATIC", L"Password", SS_LEFT | SS_CENTERIMAGE, IdPasswordLabel);
    add(L"EDIT", L"", ES_AUTOHSCROLL | ES_PASSWORD | WS_BORDER | WS_TABSTOP, IdPassword);
    add(L"STATIC", L"Gadget stores an encrypted session on this PC. Your password is never saved.",
        SS_LEFT | SS_NOPREFIX, IdNote);
    add(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, IdResult);
    add(L"BUTTON", L"Remove saved sign-in", BS_PUSHBUTTON | WS_TABSTOP, IdRemove);
    add(L"BUTTON", L"Sign in", BS_PUSHBUTTON | WS_TABSTOP, IdSignIn);
    refreshAccount(context);
    layoutAccounts(context);
    if (context.embedded) ShowWindow(GetDlgItem(context.window, IdClose), SW_HIDE);
}

void setAccountBusy(AccountContext &context, bool busy) {
    context.signingIn = busy;
    if (context.library) return;
    for (int id : {IdForumProvider, IdName, IdPassword, IdSignIn, IdRemove})
        EnableWindow(GetDlgItem(context.window, id), !busy);
}

void setupGoogleClient(AccountContext &context) {
    if (context.signingIn) return;
    std::array<wchar_t, 32768> path{};
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog); dialog.hwndOwner = context.window;
    dialog.lpstrTitle = L"Select Kiki Gadget's Google Desktop OAuth client JSON";
    dialog.lpstrFilter = L"Google OAuth client JSON (*.json)\0*.json\0\0";
    dialog.lpstrFile = path.data(); dialog.nMaxFile = static_cast<DWORD>(path.size());
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog)) return;
    std::wstring error;
    if (context.google.importClient(path.data(), &error)) {
        SetWindowTextW(GetDlgItem(context.window, IdResult), L"Google app setup saved.");
    } else native::notice::show(context.window, error.c_str(), L"Google app setup", MB_OK | MB_ICONERROR);
}

bool prepareGoogleAccountChange(HWND window) {
    if (native::drive_tables::driveTableDownloadActive() || native::stern_download_window::sternDownloadInProgress()) {
        native::notice::show(window, L"Finish the current download before changing accounts.",
                             L"Shared Library", MB_OK | MB_ICONINFORMATION);
        return false;
    }
    return true;
}

using Access = private_library::State;

void discardSharedOffers(AppState &app) {
    app.sharedAccessCheck.cancel();
    setSharedAccess(&app, false);
    app.availableUpdateCheck.cancel();
    app.checklistAlert.reset();
    update_preview::forgetSharedChoices(app.paths.configDirectory);
    native::stern_download_window::refreshSharedDownloads();
    std::wstring error;
    app.nextAvailableUpdateCheck = 0;
    if (!native::drive_tables::driveTableDownloadActive())
        native::drive_tables::closeDriveTablesWindow();
    invalidateAvailableUpdateBadges(&app);
}

void showAccess(AccountContext &context, Access state, bool restoreFocus = false) {
    const auto account = context.google.account();
    const auto view = private_library::present(state, account.signedIn);
    const HWND window = context.window;
    const auto show = [window](int id, bool visible) {
        ShowWindow(GetDlgItem(window, id), visible ? SW_SHOW : SW_HIDE);
    };
    context.access = state;
    const auto heading = account.signedIn ? account.name : std::wstring(L"Google account");
    SetDlgItemTextW(window, IdGoogleStatus, heading.c_str());
    InvalidateRect(GetDlgItem(window, IdGoogleStatus), nullptr, FALSE);
    SetDlgItemTextW(window, IdGoogleNote, view.description);
    SetDlgItemTextW(window, IdResult, L"");
    if (view.action) SetDlgItemTextW(window, IdGoogleSignIn, view.action);
    show(IdGoogleSignIn, view.action != nullptr);
    show(IdGoogleRemove, view.action && account.signedIn);
    show(IdCancelSignIn, view.cancel);
    SetDlgItemTextW(window, IdRetry, state == Access::Connected ? L"Refresh" : L"Retry");
    show(IdRetry, view.retry);
    if (restoreFocus && IsWindowVisible(window) && (view.action || view.cancel))
        SetFocus(GetDlgItem(window, view.cancel ? IdCancelSignIn : view.retry ? IdRetry : IdGoogleSignIn));
}

void beginGoogleSignOut(AccountContext &context) {
    if (context.signingIn) return;
    if(!prepareGoogleAccountChange(context.window))return;
    setAccountBusy(context, true);
    showAccess(context, Access::SigningOut);
    HWND target=context.window;
    context.workers.run([target](const native::tool_workers::CancelToken &) {
        auto result=std::make_unique<SignInResult>();result->removed=true;
        native::google_drive::Session session(native::centralDataRoot());
        result->ok=session.signOut(&result->error);
        native::tool_workers::postResult(target,kSignInFinished,0,std::move(result));
    });
}

// Both account management and the Guided Setup prompt use the same account-change
// safeguards. The prompt itself decides when a browser may be opened.
private_library::Outcome signInWithBrowser(AppState &app,
                                          const std::function<bool()> &cancelled) {
    private_library::Outcome result;
    native::google_drive::Session session(native::centralDataRoot());
    result.ok = session.signIn([](const std::wstring &url) {
        return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
    }, cancelled, &result.error, [&app](const std::wstring &line) { app.log.write(line); }, &result.notInvited);
    if (!result.ok && !cancelled())
        app.log.write(L"[download-account] provider=GoogleDrive result=failure " + result.error);
    return result;
}

void beginGoogleSignIn(AccountContext &context, bool checkSaved = false) {
    if (context.signingIn) return;
    if (!checkSaved && !context.google.configured()) {
        if (context.access != Access::MissingClient) {
            showAccess(context, Access::MissingClient, true);
            return;
        }
        setupGoogleClient(context);
        if (!context.google.configured()) return;
    }
    const auto previous = context.google.account();
    if (checkSaved && !previous.signedIn) {
        showAccess(context, Access::SignedOut);
        return;
    }
    if (!checkSaved && previous.signedIn && !prepareGoogleAccountChange(context.window)) return;
    context.beforeRequest = previous.signedIn && context.access == Access::SignedOut
        ? Access::Unchecked : context.access;
    setAccountBusy(context, true);
    showAccess(context, checkSaved ? Access::Checking : Access::Waiting, !checkSaved);
    context.workers.run([target = context.window, app = context.app, previous, checkSaved]
                        (const native::tool_workers::CancelToken &cancel) {
        auto result = std::make_unique<SignInResult>();
        result->previousEmail = previous.name;
        if (checkSaved) {
            result->checking = true;
            native::google_drive::Session session(native::centralDataRoot());
            result->ok = session.checkMembership(&result->error, &result->needsSignIn,
                [app](const std::wstring &line) { app->log.write(line); }, &result->notInvited);
            result->cancelled = cancel->load();
        } else {
            const auto outcome = signInWithBrowser(*app, [cancel] { return cancel->load(); });
            result->ok = outcome.ok;
            result->notInvited = outcome.notInvited;
            result->error = outcome.error;
            result->cancelled = !result->ok && cancel->load();
        }
        if (result->ok && !cancel->load()) {
            native::google_drive::Session session(native::centralDataRoot());
            result->catalogReady = native::google_drive::systemGrants(session).verified &&
                !cancel->load() && native::google_drive::gameFiles(session).verified;
            if (checkSaved && cancel->load()) result->cancelled = true;
        }
        native::tool_workers::postResult(target, kSignInFinished, 0, std::move(result));
    });
}

void finishAccess(AccountContext &context, const SignInResult &result) {
    const auto account = context.google.account();
    const bool saved = account.signedIn;
    const bool changed = result.removed ? !saved : account.name != result.previousEmail;
    const bool accessLost = result.checking && !result.cancelled && !result.ok;
    const bool refreshed = result.checking && result.ok && !result.cancelled && context.beforeRequest != Access::Unchecked;
    if (changed || accessLost || refreshed || (!result.checking && result.ok)) {
        discardSharedOffers(*context.app);
        // An idle media browser may still display offers from the previous account.
        native::backglass::closeBackglassWindow();
        context.pausedBackglass = nullptr;
    }
    const bool focus = IsChild(context.window, GetFocus()) || GetFocus() == nullptr;
    if (result.removed) {
        showAccess(context, saved ? Access::SignOutFailed : Access::SignedOut, focus);
        if (!saved && !result.ok) SetDlgItemTextW(context.window, IdResult, result.error.c_str());
    } else if (changed && !result.ok && saved) {
        showAccess(context, Access::Unchecked, focus);
        SetDlgItemTextW(context.window, IdResult, result.error.c_str());
    } else if (result.cancelled) {
        showAccess(context, saved ? context.beforeRequest : Access::SignedOut, focus);
    } else {
        // A failed optional catalog does not revoke a verified membership.
        if (result.ok && saved) setSharedAccess(context.app, true);
        showAccess(context, result.ok && saved ? (result.catalogReady ? Access::Connected : Access::CatalogUnavailable) :
                            result.notInvited ? Access::NotInvited :
                            result.needsSignIn ? Access::Reauthenticate : Access::Unavailable, focus);
        if (!result.checking && !result.ok && saved)
            SetDlgItemTextW(context.window, IdResult, L"Your saved account has not changed.");
    }
}

void beginAccountSignIn(AccountContext &context) {
    if (context.signingIn) return;
    const auto name = textOf(GetDlgItem(context.window, IdName));
    const auto password = textOf(GetDlgItem(context.window, IdPassword));
    if (name.empty() || password.empty()) {
        SetWindowTextW(GetDlgItem(context.window, IdResult), L"Enter your name or email and password.");
        SetFocus(GetDlgItem(context.window, name.empty() ? IdName : IdPassword));
        return;
    }
    setAccountBusy(context, true);
    SetWindowTextW(GetDlgItem(context.window, IdPassword), L"");
    SetWindowTextW(GetDlgItem(context.window, IdResult), (L"Signing in to " + std::wstring(vpu::providerName(context.session.provider())) + L"...").c_str());
    HWND target = context.window;
    native::SessionLog *log = &context.app->log;
    const auto provider = context.session.provider();
    context.workers.run([target, log, name, password, provider](const native::tool_workers::CancelToken &) {
        auto result = std::make_unique<SignInResult>();
        vpu::Session session(native::centralDataRoot(), provider);
        result->ok = session.signIn(name, password, &result->error,
            [log](const std::wstring &line) { log->write(line); });
        native::tool_workers::postResult(target, kSignInFinished, 0, std::move(result));
    });
}

LRESULT CALLBACK accountsProcedure(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    auto *context = reinterpret_cast<AccountContext *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (message == WM_NCCREATE) {
        context = static_cast<AccountContext *>(reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
        context->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(context));
        return TRUE;
    }
    if (!context) return DefWindowProcW(window, message, wParam, lParam);
    LRESULT result = 0;
    if (message == WM_DRAWITEM) {
        const auto *item = reinterpret_cast<DRAWITEMSTRUCT *>(lParam);
        if (item->CtlID == IdGoogleStatus || item->CtlID == IdAccountStatus) {
            const auto &theme = context->brushes.theme();
            native::ui_style::drawLabel(item->hDC, item->rcItem, GetDpiForWindow(window),
                textOf(item->hwndItem), theme.background, theme.text,
                item->CtlID == IdGoogleStatus ? dialog::style::launchpad::heading : dialog::style::secondary, true);
            return TRUE;
        }
        auto buttons = kButtons;
        if (context->library)
            buttons.primary = context->access != Access::Connected && IsWindowVisible(GetDlgItem(window, IdRetry))
                ? IdRetry : IdGoogleSignIn;
        dialog::drawButton(item, context->brushes.theme(), buttons);
        return TRUE;
    }
    if (message == WM_CTLCOLORSTATIC && GetDlgCtrlID(reinterpret_cast<HWND>(lParam)) == IdNote) {
        const auto dc = reinterpret_cast<HDC>(wParam);
        SetTextColor(dc, context->brushes.theme().muted);
        SetBkColor(dc, context->brushes.theme().background);
        return reinterpret_cast<LRESULT>(context->brushes.background());
    }
    if (!context->embedded && dialog::handleFrame(window, message, wParam, lParam,
            context->brushes, kButtons, &result)) return result;
    if (context->embedded) {
        if (message == WM_CTLCOLORSTATIC || message == WM_CTLCOLOREDIT || message == WM_CTLCOLORBTN || message == WM_CTLCOLORLISTBOX)
            return chrome::colorChild(message, wParam, lParam, context->brushes.theme(), context->brushes.background(), context->brushes.panel());
        if (message == WM_ERASEBKGND) return 1;
    }
    switch (message) {
        case WM_CREATE:
            if (context->embedded) chrome::rememberTheme(window, context->brushes.theme());
            else chrome::applyFrame(window, context->brushes.theme());
            createAccountsControls(*context);
            dialog::watchButtons(window);
            return 0;
        case WM_SHOWWINDOW:
            if (context->library && wParam && !lParam && !context->cancelRequested)
                beginGoogleSignIn(*context, true);
            return DefWindowProcW(window, message, wParam, lParam);
        case WM_DPICHANGED_AFTERPARENT:
            chrome::refreshChildFonts(window);
            layoutAccounts(*context);
            return 0;
        case WM_SIZE:
            layoutAccounts(*context);
            return 0;
        case WM_PAINT:
            chrome::paintBuffered(window, [context](HDC dc, const RECT &client) {
                paintAccounts(*context, dc, client);
            });
            return 0;
        case WM_COMMAND:
            if (LOWORD(wParam) == IDCANCEL && !lParam) { SendMessageW(window, WM_CLOSE, 0, 0); return 0; }
            if (LOWORD(wParam) == IdForumProvider && HIWORD(wParam) == CBN_SELCHANGE && !context->signingIn) {
                const auto provider = SendDlgItemMessageW(window, IdForumProvider, CB_GETCURSEL, 0, 0) == 1
                    ? vpu::Provider::VPForums : vpu::Provider::VPUniverse;
                context->session = vpu::Session(native::centralDataRoot(), provider);
                SetWindowTextW(GetDlgItem(window, IdPassword), L"");
                SetWindowTextW(GetDlgItem(window, IdResult), L"");
                refreshAccount(*context);
                return 0;
            }
            if (HIWORD(wParam) != BN_CLICKED || !lParam) return 0;
            if (context->library) {
                switch (LOWORD(wParam)) {
                case IdGoogleSignIn: beginGoogleSignIn(*context); break;
                case IdGoogleRemove: beginGoogleSignOut(*context); break;
                case IdRetry: beginGoogleSignIn(*context, true); break;
                case IdCancelSignIn:
                    context->workers.cancelAll();
                    showAccess(*context, Access::Cancelling);
                    break;
                }
                return 0;
            }
            if (LOWORD(wParam) == IdSignIn) {
                beginAccountSignIn(*context);
                return 0;
            }
            if (LOWORD(wParam) == IdRemove && !context->signingIn) {
                std::wstring error;
                if (context->session.signOut(&error)) {
                    refreshAccount(*context);
                    SetWindowTextW(GetDlgItem(window, IdPassword), L"");
                    SetWindowTextW(GetDlgItem(window, IdResult), L"Saved sign-in removed from this PC.");
                    context->app->log.write(L"[download-account] provider=" + std::wstring(vpu::providerName(context->session.provider())) + L" result=sign-out");
                } else native::notice::show(window, error.c_str(), L"Could not remove saved sign-in", MB_OK | MB_ICONERROR);
                return 0;
            }
            if (LOWORD(wParam) != IdClose && LOWORD(wParam) != IDCANCEL) break;
            [[fallthrough]];
        case WM_CLOSE:
            if (context->embedded && lParam) context->closeParentWhenIdle = GetAncestor(window, GA_ROOT);
            if (context->signingIn) {
                if (context->embedded) context->cancelRequested = true;
                if (context->library) {
                    context->cancelRequested = true;
                    context->workers.cancelAll();
                }
                SetWindowTextW(GetDlgItem(window, IdResult), context->library
                    ? L"Cancelling Google sign-in..." : L"Please wait for the sign-in request to finish.");
            } else DestroyWindow(window);
            return 0;
        case kSignInFinished: {
            const std::unique_ptr<SignInResult> outcome(reinterpret_cast<SignInResult *>(lParam));
            setAccountBusy(*context, false);
            context->workers.reap();
            if (context->library) finishAccess(*context, *outcome);
            else refreshAccount(*context);
            if (context->cancelRequested) {
                const HWND parent = context->closeParentWhenIdle;
                DestroyWindow(window);
                if (parent) PostMessageW(parent, WM_CLOSE, 0, 0);
                return 0;
            }
            if (context->library) return 0;
            if (outcome->ok) {
                SetWindowTextW(GetDlgItem(window, IdResult),
                    L"Sign-in saved. Gadget will use this account for downloads from the selected site.");
            } else {
                SetWindowTextW(GetDlgItem(window, IdResult), outcome->error.c_str());
                const auto details = outcome->error + L"\n\nDiagnostic log: " + context->app->log.path();
                native::notice::show(window, details.c_str(), L"Forum sign-in failed", MB_OK | MB_ICONWARNING);
            }
            return 0;
        }
        case WM_NCDESTROY:
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            if (context->heapOwned) delete context;
            return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

}  // namespace

HWND createDownloadAccountsPanel(AppState *state, HWND parent, bool sharedLibrary) {
    WNDCLASSEXW cls{}; cls.cbSize = sizeof(cls); cls.lpfnWndProc = accountsProcedure;
    cls.hInstance = GetModuleHandleW(nullptr); cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.lpszClassName = kAccountsClass;
    if (!RegisterClassExW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return nullptr;
    auto context = std::make_unique<AccountContext>();
    context->library = sharedLibrary;
    context->app = state; context->embedded = true; context->brushes.updateDialog(state->workbench.launchpadPalette);
    if (!native::backglass::pauseBackglassForAccountManagement(&context->pausedBackglass)) return nullptr;
    HWND window = CreateWindowExW(WS_EX_CONTROLPARENT, kAccountsClass, sharedLibrary ? L"Shared Library" : L"Download accounts",
        WS_CHILD | WS_CLIPCHILDREN, 0, 0, 700, 560, parent, nullptr, cls.hInstance, context.get());
    if (window) { context->heapOwned = true; context.release(); }
    return window;
}

bool closeDownloadAccountsPanel(HWND panel) {
    if (!IsWindow(panel)) return true;
    SendMessageW(panel, WM_CLOSE, 0, 1);
    return !IsWindow(panel);
}

void showDownloadAccountsWindow(AppState *state) {
    if (!state || !state->window) return;
    WNDCLASSEXW cls{};
    cls.cbSize = sizeof(cls);
    cls.lpfnWndProc = accountsProcedure;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.lpszClassName = kAccountsClass;
    if (!RegisterClassExW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return;
    PausedBackglass pausedBackglass;
    if (!native::backglass::pauseBackglassForAccountManagement(&pausedBackglass.window)) {
        native::notice::show(state->window,
            L"Wait for the Backglass sign-in or download to finish before changing saved accounts.",
            L"Download account is in use", MB_OK | MB_ICONINFORMATION);
        return;
    }
    AccountContext context;
    context.app = state;
    context.brushes.updateDialog(state->workbench.launchpadPalette);
    HWND window = chrome::createOwnedWindow(cls.hInstance, state->window, kAccountsClass,
        L"Download accounts", accountWidth, dialog::headerHeight + accountFooter + dialog::footer,
        &context, chrome::OwnedWindowKind::Dialog);
    if (!window) return;
    native::owned_dialog::runLoop(state->window, window, GetDlgItem(window, IdName));
    // WM_QUIT may end the modal loop before the window is destroyed.
    if (IsWindow(window)) DestroyWindow(window);
    state->nextAvailableUpdateCheck = 0;
    // Context joins its worker here, while AppState and its logger still live.
}

}  // namespace kiki::gadget_app
