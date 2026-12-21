#pragma once
#include <windows.h>
#include <initializer_list>
#include <string>

namespace kiki::native::menu_groups {
// Move existing commands without losing their checked/disabled state. PopupMenu
// styles the completed tree after grouping and applying running-game locks.
inline void move(HMENU source, HMENU target, std::initializer_list<UINT> commands) {
    bool separator = false;
    for (UINT command : commands) {
        if (!command) { separator = GetMenuItemCount(target) > 0; continue; }
        MENUITEMINFOW item{};
        item.cbSize = sizeof(item);
        item.fMask = MIIM_ID | MIIM_STATE | MIIM_FTYPE | MIIM_STRING;
        if (!GetMenuItemInfoW(source, command, FALSE, &item)) continue;
        std::wstring label(item.cch + 1, L'\0');
        item.dwTypeData = label.data();
        ++item.cch;
        if (separator) { AppendMenuW(target, MF_SEPARATOR, 0, nullptr); separator = false; }
        if (GetMenuItemInfoW(source, command, FALSE, &item) &&
            InsertMenuItemW(target, GetMenuItemCount(target), TRUE, &item))
            RemoveMenu(source, command, MF_BYCOMMAND);
    }
}
inline void group(HMENU source, HMENU target, const wchar_t *label,
                  std::initializer_list<UINT> commands) {
    HMENU child = CreatePopupMenu();
    if (!child) return;
    move(source, child, commands);
    if (!GetMenuItemCount(child) || !AppendMenuW(target, MF_POPUP,
            reinterpret_cast<UINT_PTR>(child), label)) DestroyMenu(child);
}
template<class Predicate> void disable(HMENU menu, Predicate locked) {
    for (int i = 0; i < GetMenuItemCount(menu); ++i) {
        if (auto child = GetSubMenu(menu, i)) disable(child, locked);
        else if (locked(static_cast<int>(GetMenuItemID(menu, i))))
            EnableMenuItem(menu, i, MF_BYPOSITION | MF_GRAYED);
    }
}
} // namespace kiki::native::menu_groups
