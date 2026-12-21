#pragma once
#include "Preferences.h"
#include <windows.h>

namespace kiki::lite::ui {
inline constexpr int captionHeight=36, buttonWidth=45, controlsWidth=5*buttonWidth+22;
inline constexpr int updateBadgeWidth=174;

// Native frame and notification-area behavior for the main Lite window only.
class MainWindow {
public:
    bool attach(HWND window, const fs::path &settings);
    ~MainWindow();
    void updatesAvailable(bool available);
    static int hitTest(POINT point, RECT client, int dpi, bool maximized, bool update=false);
private:
    HWND window_=nullptr;
    fs::path settings_;
    bool inTray_=false, asking_=false, update_=false;
    void minimize();
    bool addIcon();
    void removeIcon();
    void restore();
    void menu();
    static LRESULT CALLBACK proc(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
};
} // namespace kiki::lite::ui
