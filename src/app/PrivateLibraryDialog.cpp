#include "PrivateLibraryDialog.h"
#include "modules/workspace/shell/DialogChrome.h"
#include "modules/workspace/shell/ToolWorkerPool.h"
#include "platform/windows/dialogs/OwnedDialog.h"

namespace kiki::gadget_app::private_library {
namespace {
using namespace kiki::native;
constexpr wchar_t title[] = L"Shared Library";
constexpr wchar_t className[] = L"KikiPrivateLibrarySignIn";
constexpr UINT finished = WM_APP + 1;
enum Control { Intro = 8100, Status };

struct Dialog {
    const Prepare &prepare;
    const Work &work;
    HWND window = nullptr;
    tool_chrome::ThemeBrushes brushes;
    bool busy = false, closing = false, accepted = false;
    tool_workers::WorkerPool workers;

    Dialog(const Prepare &prepare, const Work &work) : prepare(prepare), work(work) {}

    void start(bool checkSaved) {
        if (busy) return;
        std::wstring error;
        if (!checkSaved && !prepare(window, error)) {
            SetDlgItemTextW(window, Status, error.c_str());
            return;
        }
        busy = true;
        EnableWindow(GetDlgItem(window, IDOK), FALSE);
        SetFocus(GetDlgItem(window, IDCANCEL));
        SetDlgItemTextW(window, Status, checkSaved ? L"Checking your saved sign-in..."
                                                   : waiting);
        workers.run([this, checkSaved](const tool_workers::CancelToken &cancel) {
            auto result = std::make_unique<Outcome>(work(checkSaved, [cancel] { return cancel->load(); }));
            tool_workers::postResult(window, finished, 0, std::move(result));
        });
    }

    void cancel() {
        if (!busy) { DestroyWindow(window); return; }
        closing = true;
        workers.cancelAll();
        SetDlgItemTextW(window, Status, L"Cancelling sign-in...");
    }

    void layout() const {
        RECT client{};
        GetClientRect(window, &client);
        const UINT dpi = dpi_scaling::forWindow(window);
        const int w = dpi_scaling::logical(dpi, client.right);
        const int h = dpi_scaling::logical(dpi, client.bottom);
        const auto place = [&](int id, int x, int y, int width, int height) {
            dpi_scaling::place(GetDlgItem(window, id), dpi, {x, y, width, height});
        };
        constexpr int x = dialog_chrome::inset;
        place(Intro, x, 96, w - 2*x, 46);
        place(Status, x, 148, w - 2*x, h - 148 - dialog_chrome::footer - 8);
        dialog_chrome::layoutActions(window, {{IDCANCEL, 100}, {IDOK, 188}});
    }
};

LRESULT CALLBACK procedure(HWND window, UINT msg, WPARAM wp, LPARAM lp) {
    auto *s = reinterpret_cast<Dialog *>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        s = static_cast<Dialog *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
        s->window = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
    }
    if (!s) return DefWindowProcW(window, msg, wp, lp);
    LRESULT result;
    if (msg == WM_CTLCOLORSTATIC) {
        const auto &theme = s->brushes.theme();
        auto dc = reinterpret_cast<HDC>(wp);
        const bool status = GetDlgCtrlID(reinterpret_cast<HWND>(lp)) == Status;
        SetTextColor(dc, status ? (s->busy ? theme.muted : ui_style::surface_style::colors(theme).red) : theme.text);
        SetBkColor(dc, theme.background);
        return reinterpret_cast<LRESULT>(s->brushes.background());
    }
    if (dialog_chrome::handleFrame(window, msg, wp, lp, s->brushes, {0, 0, 0, IDOK}, &result)) {
        if (msg == WM_DPICHANGED) s->layout();
        return result;
    }
    switch (msg) {
    case WM_PAINT:
        tool_chrome::paintBuffered(window, [&](HDC dc, const RECT &r) {
            dialog_chrome::paintHeader(window, dc, r, s->brushes.theme(), title,
                L"Sign in to see files shared with your Google account.", 0, dialog_chrome::Mark::Folder);
        });
        return 0;
    case WM_SIZE: s->layout(); return 0;
    case WM_COMMAND:
        if (LOWORD(wp) == IDOK) { s->start(false); return 0; }
        if (LOWORD(wp) != IDCANCEL) break;
        [[fallthrough]];
    case WM_CLOSE: s->cancel(); return 0;
    case finished: {
        const std::unique_ptr<Outcome> outcome(reinterpret_cast<Outcome *>(lp));
        s->busy = false;
        s->accepted = !s->closing && outcome->ok;
        if (s->closing || s->accepted) { DestroyWindow(window); return 0; }
        SetDlgItemTextW(window, Status, outcome->notInvited ? noInvitation : outcome->needsSignIn
            ? L"Sign in again to connect your account." : outcome->error.c_str());
        EnableWindow(GetDlgItem(window, IDOK), TRUE);
        SetFocus(GetDlgItem(window, IDOK));
        return 0;
    }
    }
    return DefWindowProcW(window, msg, wp, lp);
}

HWND create(HWND owner, Dialog &s) {
    WNDCLASSW cls{};
    cls.lpfnWndProc = procedure;
    cls.hInstance = GetModuleHandleW(nullptr);
    cls.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
    cls.lpszClassName = className;
    if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return nullptr;
    MONITORINFO monitor{sizeof(MONITORINFO), {}, {}, 0};
    int width = 548;
    if (GetMonitorInfoW(MonitorFromWindow(owner, MONITOR_DEFAULTTONEAREST), &monitor))
        width = std::min(width, dpi_scaling::logical(dpi_scaling::forWindow(owner), monitor.rcWork.right - monitor.rcWork.left));
    HWND window = tool_chrome::createOwnedWindow(cls.hInstance, owner, className, title, width, 288,
                                                  &s, tool_chrome::OwnedWindowKind::Dialog);
    if (!window) return nullptr;
    tool_chrome::applyFrame(window, s.brushes.theme());
    const auto add = [&](const wchar_t *kind, const wchar_t *text, DWORD style, int id) {
        tool_chrome::addChild(window, cls.hInstance, kind, text, style, id);
    };
    add(L"STATIC", L"Google sign-in opens in your browser. You can still use installed games and local tools without signing in.",
        SS_LEFT | SS_NOPREFIX, Intro);
    add(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, Status);
    add(L"BUTTON", L"Cancel", WS_TABSTOP, IDCANCEL);
    add(L"BUTTON", signIn, WS_TABSTOP, IDOK);
    dialog_chrome::watchButtons(window);
    s.layout();
    return window;
}
} // namespace

bool show(HWND owner, const std::wstring &palette, bool hasSavedAccount, const Prepare &prepare, const Work &work) {
    Dialog s(prepare, work);
    s.brushes.updateDialog(palette);
    if (!create(owner, s)) return false;
    if (hasSavedAccount) s.start(true);
    native::owned_dialog::runLoop(owner, s.window, GetDlgItem(s.window, hasSavedAccount ? IDCANCEL : IDOK));
    if (IsWindow(s.window)) DestroyWindow(s.window);
    return s.accepted;
}
} // namespace kiki::gadget_app::private_library
