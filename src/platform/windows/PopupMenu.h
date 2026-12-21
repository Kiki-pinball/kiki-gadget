#pragma once

#include "style/Palette.h"
#include <memory>

namespace kiki::native {

// Owns the supplied popup and its submenus. The owner continues to receive
// WM_MENUSELECT and Windows manages capture, placement and keyboard traversal.
class PopupMenu {
public:
    enum class Icon { None, Star, Folder, Table, Update, Image, Files, Display, Book,
                      Sliders, Bell, Remove, Keys, Package, Download, Pulse };
    // Only the root uses command icons. For groups, pass the first available
    // child command so conditional menus need no label or position matching.
    using IconFor = Icon (*)(UINT);
    using SwatchFor = COLORREF (*)(UINT);
    PopupMenu(HWND owner, HMENU menu, const tool_theme::Theme &theme, IconFor icons = nullptr,
              SwatchFor swatches = nullptr);
    PopupMenu(HWND owner, HMENU menu, std::wstring_view palette, IconFor icons = nullptr)
        : PopupMenu(owner, menu, tool_theme::forPalette(palette), icons) {}
    ~PopupMenu();
    HMENU handle() const;
    PopupMenu(const PopupMenu &) = delete;
    PopupMenu &operator=(const PopupMenu &) = delete;
    UINT choose(POINT anchor, UINT flags = TPM_RIGHTBUTTON) const;

private:
    struct Style;
    HWND owner_;
    HMENU menu_;
    std::unique_ptr<Style> style_;
};

}  // namespace kiki::native
