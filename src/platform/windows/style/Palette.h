#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "SemanticColors.h"
#include <string_view>

namespace kiki::native {

struct DialogTheme {
    COLORREF background = RGB(35, 21, 45);
    COLORREF field = RGB(50, 32, 61);
    COLORREF selectedField = RGB(101, 59, 119);
    COLORREF text = RGB(248, 238, 252);
    COLORREF mutedText = RGB(201, 181, 210);
    COLORREF primary = RGB(226, 137, 246);
    COLORREF primaryPressed = RGB(205, 112, 227);
    COLORREF primaryText = RGB(38, 18, 43);
    COLORREF secondary = RGB(64, 39, 79);
    COLORREF secondaryPressed = RGB(75, 48, 91);
    COLORREF secondaryEdge = RGB(112, 77, 130);
    COLORREF primaryEdge = RGB(248, 208, 255);
};

} // namespace kiki::native

/* The one colour table behind every Kiki surface. A launchpad palette name
 * ("purple", "gold", "teal", "blue", "rose"; anything else reads as purple) resolves to the
 * launchpad shell colours, the tool-window theme, and the dialog theme, so
 * adding or adjusting a palette happens in style/Palette.cpp alone. */
namespace kiki::native::tool_theme {

inline constexpr COLORREF kStatusText = RGB(255, 214, 92);

/* Colors shared by every custom-chrome tool window so the Tinkering Lab,
 * its specialist tools, and the diagnostics windows read as one family. */
struct Theme {
    COLORREF background;
    COLORREF panel;
    COLORREF well;
    COLORREF edge;
    COLORREF accent;
    COLORREF button;
    COLORREF buttonPressed;
    COLORREF text;
    COLORREF muted;
};

inline constexpr Theme kDefaultTheme{
    RGB(21, 12, 27), RGB(31, 10, 42), RGB(10, 6, 14), RGB(102, 60, 122),
    RGB(197, 80, 246), RGB(45, 31, 53), RGB(90, 44, 111),
    RGB(239, 225, 246), RGB(185, 163, 196)};

// Embedded pages share the same palette shape and startup defaults.
struct EmbeddedPalette {
    COLORREF background = RGB(22, 9, 29);
    COLORREF panel = RGB(35, 13, 48);
    COLORREF edge = RGB(89, 71, 99);
    COLORREF accent = kDefaultTheme.accent;
    COLORREF text = ui_style::color::text;
    COLORREF muted = ui_style::color::muted;
};

Theme forPalette(std::wstring_view launchpadPalette);
COLORREF updateBadgeForPalette(std::wstring_view launchpadPalette);

// Use the owning dialog's palette for its shared controls as well as its surface.
inline Theme forDialog(const DialogTheme &theme) {
    return {theme.background, theme.background, theme.field, theme.secondaryEdge,
            theme.primary, theme.secondary, theme.secondaryPressed, theme.text, theme.mutedText};
}

/* Legacy packed backgrounds for embedded pages and Add Game, plus dialog
 * controls and palette labels. SurfaceStyle derives the main shell from Theme. */
struct LaunchpadPalette {
    UINT32 topbar;
    UINT32 galleryStart;
    UINT32 galleryEnd;
    UINT32 galleryGlow;
    COLORREF primaryButton;
    COLORREF secondaryButton;
    COLORREF secondaryEdge;
    const wchar_t *label;
};

LaunchpadPalette launchpadForPalette(std::wstring_view launchpadPalette);

/* The owned dialogs' theme, derived from the launchpad colours so a prompt
 * matches the shell that opened it. */
DialogTheme dialogForPalette(std::wstring_view launchpadPalette);

/* Packed 0xRRGGBB to COLORREF, and a linear blend from start toward end by
 * numerator/denominator. */
COLORREF colorRef(UINT32 packed);
COLORREF blendColor(COLORREF start, COLORREF end, int numerator,
                    int denominator);

struct ButtonColors {
    COLORREF fill;
    COLORREF edge;
    COLORREF text;
};

ButtonColors standardButton(const Theme &theme, bool pressed);
ButtonColors selectedButton(const Theme &theme);
ButtonColors disabledButton();
ButtonColors pinButton(bool pinned, bool pressed);
ButtonColors closeButton(bool pressed);
ButtonColors addButton(bool pressed);
ButtonColors removeButton(bool pressed);
ButtonColors loginButton(bool pressed);
/* The neutral header minimize icon and the accent-filled default action. */
ButtonColors minimizeButton(bool pressed);
ButtonColors primaryButton(const Theme &theme, bool pressed);

}  // namespace kiki::native::tool_theme
