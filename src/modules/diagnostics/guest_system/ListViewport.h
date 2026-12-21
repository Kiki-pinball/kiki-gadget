#pragma once

#include <windows.h>
#include <commctrl.h>
#include <algorithm>

namespace kiki::native::guest_system {

// Rows store their stable thread ID or region base in lParam.
class ListViewport {
public:
    explicit ListViewport(HWND list) : list_(list), top_(ListView_GetTopIndex(list)),
        horizontal_(GetScrollPos(list, SB_HORZ)) {
        topKey_ = key(top_, &hasTop_);
        selectedKey_ = key(ListView_GetNextItem(list, -1, LVNI_SELECTED), &hasSelected_);
        focusedKey_ = key(ListView_GetNextItem(list, -1, LVNI_FOCUSED), &hasFocused_);
    }
    void restore() const {
        const int count = ListView_GetItemCount(list_);
        if (!count) return;
        int anchor = std::clamp(top_, 0, count - 1);
        for (int row = 0; row < count; ++row) {
            bool valid = false;
            const LPARAM value = key(row, &valid);
            if (hasTop_ && valid && value == topKey_) anchor = row;
            UINT flags = 0;
            if (hasSelected_ && valid && value == selectedKey_) flags |= LVIS_SELECTED;
            if (hasFocused_ && valid && value == focusedKey_) flags |= LVIS_FOCUSED;
            ListView_SetItemState(list_, row, flags, LVIS_SELECTED | LVIS_FOCUSED);
        }
        ListView_EnsureVisible(list_, anchor, FALSE);
        RECT rowBounds{};
        if (ListView_GetItemRect(list_, anchor, &rowBounds, LVIR_BOUNDS))
            ListView_Scroll(list_, 0, (anchor - ListView_GetTopIndex(list_)) *
                (rowBounds.bottom - rowBounds.top));
        ListView_Scroll(list_, horizontal_ - GetScrollPos(list_, SB_HORZ), 0);
    }
private:
    LPARAM key(int row, bool *valid) const {
        LVITEMW item{};
        item.mask = LVIF_PARAM;
        item.iItem = row;
        *valid = row >= 0 && ListView_GetItem(list_, &item);
        return item.lParam;
    }
    HWND list_;
    int top_, horizontal_;
    LPARAM topKey_{}, selectedKey_{}, focusedKey_{};
    bool hasTop_ = false, hasSelected_ = false, hasFocused_ = false;
};
}
