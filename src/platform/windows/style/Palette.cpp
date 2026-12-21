#include "FeaturedAction.h"

#include <algorithm>

namespace kiki::native::tool_theme {
namespace {

/* Every colour one palette name resolves to, in one row. */
struct PaletteRow {
    std::wstring_view name;
    COLORREF featuredAction;
    Theme tool;
    LaunchpadPalette launchpad;
};

constexpr PaletteRow kPurple{
    L"purple", RGB(184, 255, 72),
    kDefaultTheme,
    {0x1F0C2A, 0x16091D, 0x310D43, 0xC550F6,
     RGB(189, 124, 223), RGB(35, 18, 43), RGB(89, 71, 99), L"Kiki Purple"}};

constexpr PaletteRow kGold{
    L"gold", RGB(64, 239, 255),
    {RGB(29, 16, 5), RGB(47, 28, 8), RGB(16, 9, 3), RGB(116, 77, 25),
     RGB(255, 194, 67), RGB(70, 46, 16), RGB(102, 65, 18),
     RGB(255, 246, 220), RGB(207, 180, 125)},
    {0x2A1B04, 0x1D1202, 0x3B2504, 0xFFB822,
     RGB(222, 180, 93), RGB(54, 39, 12), RGB(116, 82, 23), L"Cabinet Gold"}};

constexpr PaletteRow kTeal{
    L"teal", RGB(255, 112, 221),
    {RGB(3, 27, 25), RGB(7, 49, 46), RGB(2, 16, 16), RGB(32, 105, 98),
     RGB(40, 217, 203), RGB(13, 65, 61), RGB(17, 93, 86),
     RGB(225, 255, 251), RGB(151, 205, 199)},
    {0x052725, 0x031A18, 0x0A3B37, 0x28D9CB,
     RGB(107, 186, 181), RGB(8, 52, 49), RGB(45, 108, 104), L"Arcade Teal"}};

constexpr PaletteRow kBlue{
    L"blue", RGB(255, 206, 92),
    {RGB(9, 19, 36), RGB(14, 31, 55), RGB(5, 12, 24), RGB(63, 96, 145),
     RGB(112, 174, 255), RGB(24, 43, 73), RGB(41, 70, 110),
     RGB(235, 244, 255), RGB(163, 187, 219)},
    {0x0D1C34, 0x091324, 0x122D50, 0x70AEFF,
     RGB(139, 185, 245), RGB(19, 36, 61), RGB(63, 96, 145), L"Midnight Blue"}};

constexpr PaletteRow kRose{
    L"rose", RGB(116, 246, 211),
    {RGB(32, 13, 23), RGB(50, 20, 36), RGB(19, 7, 13), RGB(129, 65, 93),
     RGB(246, 137, 179), RGB(66, 29, 47), RGB(100, 42, 68),
     RGB(255, 236, 244), RGB(214, 167, 188)},
    {0x2D1122, 0x200D17, 0x481C34, 0xF689B3,
     RGB(236, 151, 186), RGB(53, 22, 38), RGB(129, 65, 93), L"Neon Rose"}};

const PaletteRow &rowForPalette(std::wstring_view launchpadPalette) {
    if (launchpadPalette == kGold.name) return kGold;
    if (launchpadPalette == kTeal.name) return kTeal;
    if (launchpadPalette == kBlue.name) return kBlue;
    if (launchpadPalette == kRose.name) return kRose;
    return kPurple;
}

}  // namespace

COLORREF updateBadgeForPalette(std::wstring_view launchpadPalette) {
    return rowForPalette(launchpadPalette).launchpad.primaryButton;
}

Theme forPalette(std::wstring_view launchpadPalette) {
    return rowForPalette(launchpadPalette).tool;
}

LaunchpadPalette launchpadForPalette(std::wstring_view launchpadPalette) {
    return rowForPalette(launchpadPalette).launchpad;
}

COLORREF colorRef(UINT32 packed) {
    return RGB((packed >> 16) & 0xff, (packed >> 8) & 0xff, packed & 0xff);
}

COLORREF blendColor(COLORREF start, COLORREF end, int numerator,
                    int denominator) {
    const auto channel = [&](int first, int second) {
        return first + (second - first) * numerator /
                           std::max(1, denominator);
    };
    return RGB(channel(GetRValue(start), GetRValue(end)),
               channel(GetGValue(start), GetGValue(end)),
               channel(GetBValue(start), GetBValue(end)));
}

DialogTheme dialogForPalette(std::wstring_view launchpadPalette) {
    const LaunchpadPalette palette = launchpadForPalette(launchpadPalette);
    DialogTheme theme;
    theme.background = colorRef(palette.galleryStart);
    theme.field = palette.secondaryButton;
    theme.selectedField = blendColor(
        palette.secondaryButton, palette.primaryButton, 1, 3);
    theme.text = RGB(248, 241, 251);
    theme.mutedText = RGB(199, 188, 205);
    theme.primary = palette.primaryButton;
    theme.primaryPressed = blendColor(
        palette.primaryButton, RGB(0, 0, 0), 1, 5);
    theme.primaryText = RGB(24, 18, 27);
    theme.secondary = palette.secondaryButton;
    theme.secondaryPressed = blendColor(
        palette.secondaryButton, RGB(255, 255, 255), 1, 8);
    theme.secondaryEdge = palette.secondaryEdge;
    theme.primaryEdge = blendColor(
        palette.primaryButton, RGB(255, 255, 255), 1, 2);
    return theme;
}

ButtonColors featuredActionButton(std::wstring_view palette, bool pressed, bool highContrast) {
    if (highContrast) {
        const auto fill = GetSysColor(COLOR_HIGHLIGHT), text = GetSysColor(COLOR_HIGHLIGHTTEXT);
        return pressed ? ButtonColors{text, fill, fill} : ButtonColors{fill, text, text};
    }
    const COLORREF accent = rowForPalette(palette).featuredAction;
    return {pressed ? blendColor(accent, ui_style::color::black, 1, 6) : accent,
            blendColor(accent, ui_style::color::white, 1, 3), ui_style::color::primaryText};
}

ButtonColors standardButton(const Theme &theme, bool pressed) {
    return {pressed ? theme.buttonPressed : theme.button, theme.edge,
            theme.text};
}

ButtonColors selectedButton(const Theme &theme) {
    return {theme.accent, theme.text, theme.well};
}

ButtonColors disabledButton() {
    return {RGB(35, 29, 39), RGB(62, 55, 67), RGB(112, 101, 118)};
}

ButtonColors pinButton(bool pinned, bool pressed) {
    const COLORREF fill = pinned
        ? (pressed ? RGB(65, 143, 89) : RGB(62, 224, 129))
        : (pressed ? RGB(43, 118, 72) : RGB(38, 169, 95));
    return {fill, RGB(137, 255, 181), RGB(239, 255, 244)};
}

ButtonColors closeButton(bool pressed) {
    return {pressed ? RGB(118, 31, 49) : RGB(61, 29, 44), RGB(159, 66, 87),
            RGB(255, 229, 236)};
}

ButtonColors addButton(bool pressed) {
    return {pressed ? RGB(33, 126, 72) : RGB(38, 169, 95),
            RGB(94, 226, 143), RGB(239, 255, 244)};
}

ButtonColors removeButton(bool pressed) {
    return {pressed ? RGB(139, 37, 52) : RGB(184, 48, 67),
            RGB(242, 104, 120), RGB(255, 241, 243)};
}

ButtonColors loginButton(bool pressed) {
    return {pressed ? RGB(35, 91, 166) : RGB(47, 128, 237),
            RGB(117, 174, 251), RGB(245, 250, 255)};
}

ButtonColors minimizeButton(bool pressed) {
    return {pressed ? RGB(74, 66, 84) : RGB(54, 47, 62), RGB(116, 105, 128),
            RGB(239, 232, 244)};
}

ButtonColors primaryButton(const Theme &theme, bool pressed) {
    return {pressed ? blendColor(theme.accent, RGB(0, 0, 0), 1, 5)
                    : theme.accent,
            theme.text, theme.well};
}

}  // namespace kiki::native::tool_theme
