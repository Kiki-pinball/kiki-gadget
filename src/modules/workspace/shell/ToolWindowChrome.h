#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "platform/windows/style/Style.h"

#include "ToolWindowTheme.h"
#include "platform/windows/CustomWindowChrome.h"

#include <cstddef>
#include <functional>
#include <string>
#include <string_view>

/* The custom window chrome every Kiki tool window shares: a painted header
 * that owns the caption area, pin/close icon buttons, owner-drawn rounded
 * buttons, and the resize/caption hit testing that makes the frameless
 * window behave like a native one. Behavior specific to one tool stays in
 * that tool; this module only knows about HWNDs and the theme. */
namespace kiki::native::tool_chrome {

inline constexpr int kHeaderHeight = ui_style::window::headerHeight;
inline constexpr int kHeaderIconSize = ui_style::window::iconSize;
inline constexpr int kHeaderIconTop = ui_style::window::iconTop;
inline constexpr int kHeaderMargin = ui_style::window::margin;
inline constexpr int kHeaderGap = ui_style::window::gap;
inline constexpr int kResizeBorder = ui_style::window::resizeBorder;
inline constexpr UINT kAlwaysOnTopCommand = 0x1EF0;

/* All custom-chrome top-level tools use one extended-style policy. Their
 * parent and complex children already buffer themselves, so a second
 * WS_EX_COMPOSITED surface must not be added here. */
constexpr DWORD topLevelExtendedStyle(bool initiallyPinned) {
    return initiallyPinned ? WS_EX_TOPMOST : 0;
}

HWND createTopLevelWindow(HINSTANCE instance, const wchar_t *className,
                          const wchar_t *title, int width, int height,
                          void *createParameter, bool initiallyPinned);

/* Windows owned by another Kiki window share the frame but never resize.
 * A Utility window (a progress popup) can be minimized and keeps its own
 * taskbar button because its owner is disabled while it shows; a Dialog
 * has neither, so it lives and dies with the owner's modal loop. */
enum class OwnedWindowKind { Dialog, Utility };

constexpr DWORD ownedWindowStyle(OwnedWindowKind kind) {
    return kind == OwnedWindowKind::Utility
        ? custom_window_chrome::kFixedSizeWindowStyle
        : custom_window_chrome::kModalDialogStyle;
}

constexpr DWORD ownedWindowExtendedStyle(OwnedWindowKind kind) {
    return kind == OwnedWindowKind::Utility ? WS_EX_APPWINDOW : 0;
}

/* Creates the window centered over its owner and clamped to the owner's
 * monitor work area. Width and height are logical pixels scaled to the
 * owner's DPI. */
HWND createOwnedWindow(HINSTANCE instance, HWND owner,
                       const wchar_t *className, const wchar_t *title,
                       int logicalWidth, int logicalHeight,
                       void *createParameter, OwnedWindowKind kind);

int scaled(HWND window, int logical);
int headerHeight(HWND window);
RECT browserBounds(HWND window, RECT client, int footer = 0);

/* The theme plus the GDI brushes WM_CTLCOLOR handlers hand back; update()
 * recreates them only when the launchpad palette actually changes. */
class ThemeBrushes {
public:
    ThemeBrushes() = default;
    explicit ThemeBrushes(const tool_theme::Theme &theme);
    ~ThemeBrushes();
    ThemeBrushes(const ThemeBrushes &) = delete;
    ThemeBrushes &operator=(const ThemeBrushes &) = delete;

    /* Returns true when the palette changed and the brushes were rebuilt. */
    bool update(std::wstring_view launchpadPalette);
    bool updateDialog(std::wstring_view launchpadPalette);
    const tool_theme::Theme &theme() const { return theme_; }
    HBRUSH background() const { return background_; }
    HBRUSH panel() const { return panel_; }

private:
    bool updatePalette(std::wstring_view palette, const tool_theme::Theme &theme);
    void setTheme(const tool_theme::Theme &theme);
    tool_theme::Theme theme_ = tool_theme::forPalette(L"purple");
    std::wstring palette_;
    HBRUSH background_ = nullptr;
    HBRUSH panel_ = nullptr;
};

/* Immersive dark title bar, rounded corners, and an accent border. Safe to
 * repeat when the palette changes. */
void applyFrame(HWND window, const tool_theme::Theme &theme);

/* Adds the "Always on top" system-menu entry that mirrors the pin button. */
void addAlwaysOnTopMenuItem(HWND window);
bool pinned(HWND window);
void setPinned(HWND window, bool pinned);
void syncAlwaysOnTopMenuItem(HWND window);

/* Creates a themed child; BUTTON children become owner-drawn so drawButton
 * paints them. */
HWND addChild(HWND parent, HINSTANCE instance, const wchar_t *kind,
              const wchar_t *text, DWORD style, int id);
/* Owns a per-DPI message font for the control. Repeating this replaces the
 * prior owned font, which is how WM_DPICHANGED refreshes an existing tree. */
void applyControlFont(HWND control);
void refreshChildFonts(HWND parent);
void roundChildWindow(HWND child, int logicalRadius);
/* Themes a report ListView's rows and paints its column header in the
 * theme instead of the system's light header. Safe to call again when the
 * palette changes. */
void applyListTheme(HWND list, const tool_theme::Theme &theme);
/* Paints a drop-down list combo box's face in the theme (the system draws
 * it light regardless of the window theme) and sizes its field to match
 * the tool buttons. Safe to call again when the palette changes. addChild
 * makes combos owner-drawn so the parent must route ODT_COMBOBOX
 * WM_DRAWITEM requests to drawComboItem. */
void applyComboTheme(HWND combo, const tool_theme::Theme &theme);
void drawComboItem(const DRAWITEMSTRUCT *item, const tool_theme::Theme &theme);
/* Native checkbox behavior and accessibility, with labels and marks painted
 * from the shared palette instead of Windows' fixed light-theme text. */
void applyCheckBoxTheme(HWND checkbox, const tool_theme::Theme &theme);
/* Polling refreshes call this so unchanged labels do not repaint. */
bool setTextIfChanged(HWND control, const wchar_t *text);

/* Positions header icons at the header's right edge in the given
 * left-to-right order and returns the leftmost icon's left edge so callers
 * can place more header controls. */
int layoutHeaderIcons(HWND window, const RECT &client,
                      const int *idsLeftToRight, std::size_t count);
int layoutHeaderIcons(HWND window, const RECT &client, int pinId,
                      int closeId);

/* Paints the header title and divider; titleRightInset (logical pixels)
 * keeps the title clear of header controls. */
void paintHeader(HWND window, HDC device, const RECT &client,
                 const tool_theme::Theme &theme, const wchar_t *title,
                 int titleRightInset);
void paintBuffered(HWND window,
                   const std::function<void(HDC, const RECT &)> &paint);

enum class Glyph { Label, Pin, Close, Minimize, Maximize, Restore };
void drawButton(const DRAWITEMSTRUCT *item, const tool_theme::Theme &theme,
                const tool_theme::ButtonColors &colors, Glyph glyph,
                bool pinned, bool circular = false);

/* Which control ids carry the header icons and which one is the accent
 * painted default action; zero means the window has no such button. */
struct HeaderButtons {
    int pin = 0;
    int close = 0;
    int minimize = 0;
    int primary = 0;
};
/* Standard, header-icon, primary, and disabled appearances for a button. */
void drawStandardButton(const DRAWITEMSTRUCT *item,
                        const tool_theme::Theme &theme,
                        const HeaderButtons &buttons);
void drawStandardButton(const DRAWITEMSTRUCT *item,
                        const tool_theme::Theme &theme, int pinId,
                        int closeId);

/* How WM_NCHITTEST reads the frameless client area. */
struct FramePolicy {
    bool resizable = true;
    /* Logical height of the band that drags the window. */
    int captionHeight = kHeaderHeight;
};
inline constexpr FramePolicy kResizableFrame{};
inline constexpr FramePolicy kFixedFrame{false, kHeaderHeight};

/* The pure classification behind hitTest, in one pixel space, so a frame
 * policy can be checked without a window. */
constexpr LRESULT classifyFramePoint(POINT point, const RECT &client,
                                     int border, int captionHeight,
                                     bool resizable) {
    if (resizable) {
        const bool left = point.x < border;
        const bool right = point.x >= client.right - border;
        const bool top = point.y < border;
        const bool bottom = point.y >= client.bottom - border;
        if (top && left) return HTTOPLEFT;
        if (top && right) return HTTOPRIGHT;
        if (bottom && left) return HTBOTTOMLEFT;
        if (bottom && right) return HTBOTTOMRIGHT;
        if (left) return HTLEFT;
        if (right) return HTRIGHT;
        if (top) return HTTOP;
        if (bottom) return HTBOTTOM;
    }
    return point.y < captionHeight ? HTCAPTION : HTCLIENT;
}

/* WM_NCHITTEST for the frameless tool frame: resize borders when the
 * policy allows them, the header as caption, and header controls as
 * client. */
LRESULT hitTest(HWND window, LPARAM lParam, const int *headerControlIds,
                std::size_t headerControlCount,
                const FramePolicy &policy = kResizableFrame);

/* WM_CTLCOLOR* for tool children: statics on the background, edits and
 * lists on the panel. */
LRESULT colorChild(UINT message, WPARAM wParam, LPARAM lParam,
                   const tool_theme::Theme &theme, HBRUSH background,
                   HBRUSH panel);

/* The frame messages every owned dialog answers the same way: the
 * frameless client area, fixed-frame hit testing with the header icons as
 * client, DPI moves with refreshed control fonts, background erase, button
 * painting, and child colours. Returns true when the message was fully
 * handled and *result carries the answer. */
bool handleOwnedDialogFrame(HWND window, UINT message, WPARAM wParam,
                            LPARAM lParam, const ThemeBrushes &brushes,
                            const HeaderButtons &buttons, LRESULT *result);

/* Controls and nested prompts inherit the closest themed window. A caller
 * can supply its own palette for an owner outside the themed window tree. */
void rememberTheme(HWND window, const tool_theme::Theme &theme);
tool_theme::Theme rememberedTheme(HWND window,
    const tool_theme::Theme &fallback = tool_theme::kDefaultTheme);

}  // namespace kiki::native::tool_chrome
