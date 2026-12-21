#pragma once

#include "modules/workspace/shell/DialogChrome.h"
#include "platform/windows/dialogs/OwnedDialog.h"
#include <commctrl.h>
#include <atomic>
#include <functional>
#include <thread>
#include <vector>

namespace kiki::gadget_app::discovery {
namespace chrome = native::tool_chrome;
// Shared lifetime and cancellation for the two modal discovery workflows.
// Workers never touch controls; completion joins before publishing their result.
struct Dialog {
    static constexpr int Search = 9000, Status = 9001, Close = 9002;
    static constexpr UINT Finished = WM_APP + 0x510;
    HWND window = nullptr;
    chrome::ThemeBrushes brushes;
    std::wstring title, workerError;
    std::atomic<bool> cancelled{false};
    bool busy = false, closing = false;
    std::thread worker;
    std::function<void()> completion;
    std::vector<HWND> disabled;
    virtual ~Dialog() { cancelled = true; if (worker.joinable()) worker.join(); }
    virtual void create() = 0;
    virtual void layout() = 0;
    virtual void command(int, int) = 0;
    bool dialogStyle = false;
    virtual void paintHeader(HDC dc, const RECT &r) {
        chrome::paintHeader(window, dc, r, brushes.theme(), title.c_str(), 100);
    }
    virtual void paint(HDC, const RECT &) {}
    virtual bool drawItem(const DRAWITEMSTRUCT &) { return false; }
    virtual HWND initialFocus() const { return control(Search); }
    virtual void idle() {}
    virtual void destroy() {}
    int px(int n) const { return chrome::scaled(window, n); }
    HWND control(int id) const { return GetDlgItem(window, id); }
    HWND add(const wchar_t *kind, const wchar_t *text, DWORD style, int id) {
        return chrome::addChild(window, GetModuleHandleW(nullptr), kind, text, style, id);
    }
    void place(int id, int x, int y, int w, int h) {
        MoveWindow(control(id), px(x), px(y), px(w), px(h), TRUE);
    }
    std::wstring text(int id) const {
        std::wstring value(GetWindowTextLengthW(control(id)) + 1, L'\0');
        GetWindowTextW(control(id), value.data(), static_cast<int>(value.size()));
        value.resize(value.size() - 1); return value;
    }
    virtual void status(const std::wstring &value) { SetWindowTextW(control(Status), value.c_str()); }
    void searchEdit(int id, const std::wstring &initial) {
        HWND edit = add(L"EDIT", initial.c_str(), WS_TABSTOP | ES_AUTOHSCROLL, id);
        SendMessageW(edit, EM_SETLIMITTEXT, 300, 0);
        SetWindowSubclass(edit, [](HWND w, UINT m, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) -> LRESULT {
            if (m == WM_GETDLGCODE && lp && reinterpret_cast<MSG *>(lp)->wParam == VK_RETURN)
                return DLGC_WANTALLKEYS;
            if (m == WM_KEYDOWN && wp == VK_RETURN) {
                SendMessageW(GetParent(w), WM_COMMAND, MAKEWPARAM(Search, BN_CLICKED), 0);
                return 0;
            }
            return DefSubclassProc(w, m, wp, lp);
        }, 1, 0);
    }
    void start(std::function<void()> work, std::function<void()> done) {
        if (busy) return;
        busy = true; cancelled = false; workerError.clear(); completion = std::move(done);
        disabled.clear();
        for (HWND child = GetWindow(window, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT))
            if (GetDlgCtrlID(child) != Close && GetDlgCtrlID(child) != Status && IsWindowEnabled(child)) {
                disabled.push_back(child); EnableWindow(child, FALSE);
            }
        worker = std::thread([this, work = std::move(work)] {
            try { work(); } catch (...) { workerError = L"The operation could not finish. Please try again."; }
            PostMessageW(window, Finished, 0, 0);
        });
    }
    static LRESULT CALLBACK procedure(HWND w, UINT m, WPARAM wp, LPARAM lp) {
        auto *s = reinterpret_cast<Dialog *>(GetWindowLongPtrW(w, GWLP_USERDATA));
        if (m == WM_NCCREATE) {
            s = static_cast<Dialog *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
            s->window = w; SetWindowLongPtrW(w, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(s));
        }
        if (!s) return DefWindowProcW(w, m, wp, lp);
        LRESULT frame = 0;
        if (m == WM_NCHITTEST && s->dialogStyle) {
            const int close = Close;
            return chrome::hitTest(w, lp, &close, 1, {false, native::dialog_chrome::headerHeight});
        }
        if (native::owned_dialog::handleFrame(w, m, wp, lp, s->px(chrome::kHeaderHeight), &frame)) return frame;
        switch (m) {
        case WM_CREATE:
            chrome::applyFrame(w, s->brushes.theme());
            s->add(L"BUTTON", L"Close", WS_TABSTOP, Close);
            s->add(L"STATIC", L"", SS_LEFT, Status);
            s->create(); s->layout(); SetTimer(w, 1, 100, nullptr); return 0;
        case WM_COMMAND:
            if (LOWORD(wp) == Close || LOWORD(wp) == IDCANCEL) SendMessageW(w, WM_CLOSE, 0, 0);
            else if (!s->busy) s->command(LOWORD(wp), HIWORD(wp));
            return 0;
        case Finished: {
            if (s->worker.joinable()) s->worker.join();
            s->busy = false;
            for (HWND child : s->disabled) EnableWindow(child, TRUE);
            s->disabled.clear();
            if (s->closing) { DestroyWindow(w); return 0; }
            auto done = std::move(s->completion);
            if (!s->workerError.empty()) s->status(s->workerError);
            else if (done) done();
            return 0;
        }
        case WM_TIMER: s->idle(); return 0;
        case WM_DPICHANGED: {
            const auto *r = reinterpret_cast<RECT *>(lp);
            SetWindowPos(w, nullptr, r->left, r->top, r->right-r->left, r->bottom-r->top, SWP_NOZORDER);
            chrome::refreshChildFonts(w); s->layout(); return 0;
        }
        case WM_SIZE: s->layout(); return 0;
        case WM_PAINT:
            chrome::paintBuffered(w, [s](HDC dc, const RECT &r) {
                FillRect(dc, &r, s->brushes.background());
                s->paintHeader(dc, r);
                s->paint(dc, r);
            }); return 0;
        case WM_DRAWITEM:
            if (lp && s->drawItem(*reinterpret_cast<const DRAWITEMSTRUCT *>(lp))) return TRUE;
            chrome::drawStandardButton(reinterpret_cast<DRAWITEMSTRUCT *>(lp), s->brushes.theme(), {0, Close, 0, Search}); return TRUE;
        case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX: {
            return chrome::colorChild(m, wp, lp, s->brushes.theme(),
                s->brushes.background(), s->brushes.panel());
        }
        case WM_ERASEBKGND: return 1;
        case WM_CLOSE:
            if (s->busy) { s->closing = true; s->cancelled = true; s->status(L"Cancelling; waiting for the current operation to finish..."); }
            else DestroyWindow(w);
            return 0;
        case WM_DESTROY: KillTimer(w, 1); s->destroy(); return 0;
        case WM_NCDESTROY: SetWindowLongPtrW(w, GWLP_USERDATA, 0); break;
        }
        return DefWindowProcW(w, m, wp, lp);
    }
    void show(HWND owner, const std::wstring &palette, int width, int height) {
        if (dialogStyle) brushes.updateDialog(palette);
        else brushes.update(palette);
        WNDCLASSEXW cls{};
        cls.cbSize = sizeof(cls);
        cls.lpfnWndProc = procedure; cls.hInstance = GetModuleHandleW(nullptr);
        cls.hCursor = LoadCursorW(nullptr, IDC_ARROW); cls.lpszClassName = L"KikiDiscoveryDialog";
        if (!RegisterClassExW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return;
        HWND dialog = chrome::createOwnedWindow(cls.hInstance, owner, cls.lpszClassName,
            title.c_str(), width, height, this, chrome::OwnedWindowKind::Utility);
        if (!dialog) return;
        SetWindowLongPtrW(dialog, GWL_STYLE, GetWindowLongPtrW(dialog, GWL_STYLE) | WS_CLIPCHILDREN);
        native::owned_dialog::runLoop(owner, dialog, initialFocus());
        cancelled = true;
        if (worker.joinable()) worker.join();
        if (IsWindow(dialog)) DestroyWindow(dialog);
        window = nullptr;
    }
};
} // namespace kiki::gadget_app::discovery
