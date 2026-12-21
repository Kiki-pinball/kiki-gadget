#include "MainWindow.h"
#include "ChoiceWindow.h"
#include "ErrorLog.h"
#include "Strings.h"
#include "Widgets.h"
#include "platform/windows/PortableEnvironment.h"
#include <FL/Fl.H>
#include <commctrl.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

namespace kiki::lite::ui {
namespace {
constexpr UINT iconId=1, trayMessage=WM_APP+0x565;
const UINT taskbarCreated=RegisterWindowMessageW(L"TaskbarCreated");
NOTIFYICONDATAW trayIcon(HWND window) {
    NOTIFYICONDATAW icon{};
    icon.cbSize=sizeof(icon);
    icon.hWnd=window;
    icon.uID=iconId;
    return icon;
}
}

bool MainWindow::attach(HWND window,const fs::path &settings) {
    if (!SetWindowSubclass(window,proc,iconId,reinterpret_cast<DWORD_PTR>(this))) return false;
    window_=window;
    settings_=settings;
    // Windows 11 can draw a separate one-pixel compositor border. Older
    // versions ignore this attribute and use the non-client handlers below.
    constexpr COLORREF noBorder=DWMWA_COLOR_NONE;
    DwmSetWindowAttribute(window,DWMWA_BORDER_COLOR,&noBorder,sizeof(noBorder));
    return true;
}

MainWindow::~MainWindow() {
    removeIcon();
    if (window_) RemoveWindowSubclass(window_,proc,iconId);
}

bool MainWindow::addIcon() {
    auto icon=trayIcon(window_);
    icon.uFlags=NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    icon.uCallbackMessage=trayMessage;
    icon.hIcon=LoadIconW(GetModuleHandleW(nullptr),MAKEINTRESOURCEW(1));
    lstrcpynW(icon.szTip,native::wide(update_ ? strings::trayUpdate : strings::windowTitle).c_str(),ARRAYSIZE(icon.szTip));
    if (!icon.hIcon || !Shell_NotifyIconW(NIM_ADD,&icon)) return false;
    inTray_=true;
    icon.uVersion=NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION,&icon);
    return true;
}

void MainWindow::updatesAvailable(bool available) {
    if (update_==available) return;
    update_=available;
    if (!inTray_) return;
    auto icon=trayIcon(window_);
    icon.uFlags=NIF_TIP | NIF_SHOWTIP | NIF_INFO;
    lstrcpynW(icon.szTip,native::wide(available ? strings::trayUpdate : strings::windowTitle).c_str(),ARRAYSIZE(icon.szTip));
    if (available) {
        icon.dwInfoFlags=NIIF_INFO | NIIF_NOSOUND | NIIF_RESPECT_QUIET_TIME;
        lstrcpynW(icon.szInfoTitle,native::wide(strings::windowTitle).c_str(),ARRAYSIZE(icon.szInfoTitle));
        lstrcpynW(icon.szInfo,native::wide(strings::actionsAvailable).c_str(),ARRAYSIZE(icon.szInfo));
    }
    Shell_NotifyIconW(NIM_MODIFY,&icon);
}

void MainWindow::removeIcon() {
    if (!inTray_) return;
    auto icon=trayIcon(window_);
    Shell_NotifyIconW(NIM_DELETE,&icon);
    inTray_=false;
}

void MainWindow::restore() {
    removeIcon();
    errors::context("main window");
    ShowWindow(window_,IsIconic(window_) ? SW_RESTORE : SW_SHOW);
    const auto popup=GetLastActivePopup(window_);
    SetForegroundWindow(popup && IsWindowVisible(popup) ? popup : window_);
}

void MainWindow::menu() {
    const auto menu=CreatePopupMenu();
    if (!menu) { restore(); return; }
    AppendMenuW(menu,MF_STRING,1,strings::trayOpen);
    AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
    AppendMenuW(menu,MF_STRING,2,strings::trayExit);
    SetMenuDefaultItem(menu,1,FALSE);
    POINT cursor{};
    GetCursorPos(&cursor);
    SetForegroundWindow(window_);
    const auto action=TrackPopupMenu(menu,TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY,
                                     cursor.x,cursor.y,0,window_,nullptr);
    DestroyMenu(menu);
    PostMessageW(window_,WM_NULL,0,0);
    if (action==1) restore();
    if (action==2) PostMessageW(window_,WM_CLOSE,0,0);
}

void MainWindow::minimize() {
    if (asking_ || inTray_ || Fl::modal()) return;
    auto destination=minimizePreference(settings_);
    if (destination==Minimize::Ask) {
        asking_=true;
        errors::context("minimize prompt");
        ChoiceWindow dialog(strings::minimizePrompt,strings::minimizeHint,"",
            {{1,native::wide(strings::minimizeTaskbar),native::wide(strings::minimizeTaskbarHint)},
             {2,native::wide(strings::minimizeTray),native::wide(strings::minimizeTrayHint)}},
            1,strings::minimize,true);
        const int result=dialog.ask(window_);
        asking_=false;
        errors::context("main window");
        if (!result || !window_) return;
        destination=result==1 ? Minimize::Taskbar : Minimize::Tray;
        if (dialog.remembered() && !saveMinimizePreference(settings_,destination))
            showAlert(strings::minimizeSaveError);
    }
    if (destination==Minimize::Tray) {
        // Keep FLTK's native handle and event loop alive for restoration.
        if (addIcon()) { errors::context("system tray"); ShowWindow(window_,SW_HIDE); return; }
        showAlert(strings::trayUnavailable);
    }
    ShowWindow(window_,SW_MINIMIZE);
}

int MainWindow::hitTest(POINT p,RECT bounds,int dpi,bool maximized,bool update) {
    const int border=MulDiv(5,dpi,96);
    if (!maximized) {
        const bool l=p.x<border, r=p.x>=bounds.right-border;
        if (p.y<border) return l ? HTTOPLEFT : r ? HTTOPRIGHT : HTTOP;
        if (p.y>=bounds.bottom-border) return l ? HTBOTTOMLEFT : r ? HTBOTTOMRIGHT : HTBOTTOM;
        if (l || r) return l ? HTLEFT : HTRIGHT;
    }
    const int controls=controlsWidth+(update ? updateBadgeWidth : 0);
    if (p.y<MulDiv(captionHeight,dpi,96) && p.x<bounds.right-MulDiv(controls,dpi,96))
        return HTCAPTION;
    return HTCLIENT;
}

LRESULT CALLBACK MainWindow::proc(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data) {
    auto &self=*reinterpret_cast<MainWindow *>(data);
    if (taskbarCreated && msg==taskbarCreated && self.inTray_) {
        self.inTray_=false;
        if (!self.addIcon()) self.restore();
        return 0;
    }
    switch (msg) {
    // WS_THICKFRAME provides native sizing, but Lite paints the entire
    // frame. A default inactive frame would overpaint the client edges.
    case WM_NCCALCSIZE:
    case WM_NCPAINT:
        return 0;
    case WM_NCACTIVATE:
        InvalidateRect(hwnd,nullptr,FALSE);
        return DefSubclassProc(hwnd,msg,wp,-1);
    case WM_NCHITTEST: {
        POINT point{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
        ScreenToClient(hwnd,&point);
        RECT bounds{};
        GetClientRect(hwnd,&bounds);
        return hitTest(point,bounds,GetDpiForWindow(hwnd),IsZoomed(hwnd),self.update_);
    }
    case WM_GETMINMAXINFO: {
        auto *sizes=reinterpret_cast<MINMAXINFO *>(lp);
        const auto dpi=GetDpiForWindow(hwnd);
        sizes->ptMinTrackSize={MulDiv(width,dpi,96),MulDiv(height+captionHeight,dpi,96)};
        MONITORINFO info{};
        info.cbSize=sizeof(info);
        if (GetMonitorInfoW(MonitorFromWindow(hwnd,MONITOR_DEFAULTTONEAREST),&info)) {
            sizes->ptMaxPosition={info.rcWork.left-info.rcMonitor.left,info.rcWork.top-info.rcMonitor.top};
            sizes->ptMaxSize={info.rcWork.right-info.rcWork.left,info.rcWork.bottom-info.rcWork.top};
        }
        return 0;
    }
    case WM_SYSCOMMAND:
        if ((wp&0xfff0)==SC_MINIMIZE) { self.minimize(); return 0; }
        break;
    case trayMessage:
        if (self.inTray_) {
            switch (LOWORD(lp)) {
            case NIN_BALLOONUSERCLICK: case NIN_SELECT: case NIN_KEYSELECT: case WM_LBUTTONUP: self.restore(); break;
            case WM_CONTEXTMENU: case WM_RBUTTONUP: self.menu(); break;
            }
        }
        return 0;
    case WM_NCDESTROY:
        self.removeIcon();
        self.window_=nullptr;
        RemoveWindowSubclass(hwnd,proc,iconId);
        break;
    }
    return DefSubclassProc(hwnd,msg,wp,lp);
}
} // namespace kiki::lite::ui
