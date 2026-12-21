#include "VpsPanel.h"
#include "modules/workspace/shell/ThemedListBox.h"
#include "platform/windows/WindowRedrawBatch.h"
#include <algorithm>

namespace kiki::gadget_app::vps_ui {

void Panel::addList(int id, const wchar_t *name) {
    HWND list = add(L"LISTBOX", name, LBS_NOTIFY | LBS_OWNERDRAWFIXED | LBS_HASSTRINGS |
                    LBS_NOINTEGRALHEIGHT | WS_TABSTOP | LBS_WANTKEYBOARDINPUT, id);
    auto t = brushes.theme();
    t.panel = colors.well;
    native::themed_list_box::setTheme(list, t);
    SetWindowSubclass(list, [](HWND w, UINT m, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) -> LRESULT {
        if (m == WM_GETDLGCODE && lp && reinterpret_cast<MSG *>(lp)->wParam == VK_RETURN)
            return DLGC_WANTALLKEYS;
        if (m == WM_KEYDOWN && wp == VK_RETURN) {
            SendMessageW(GetParent(w), WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(w), LBN_DBLCLK),
                         reinterpret_cast<LPARAM>(w));
            return 0;
        }
        return DefSubclassProc(w, m, wp, lp);
    }, 1, 0);
}

void Panel::placeList(int id, Bounds bounds, int rowHeight) {
    HWND list = control(id);
    const int heightPx = MulDiv(rowHeight, cy, height);
    if (SendMessageW(list, LB_GETITEMHEIGHT, 0, 0) != heightPx)
        SendMessageW(list, LB_SETITEMHEIGHT, 0, heightPx);
    showControl(id, bounds);
}

void Panel::fillList(int id, const std::vector<std::wstring> &items, int index) {
    HWND list = control(id);
    const native::WindowRedrawBatch redraw(list);
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    SendMessageW(list, LB_INITSTORAGE, items.size(), 64 * items.size());
    for (const auto &label : items)
        SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
    if (!items.empty()) {
        const int chosen = std::clamp<int>(index, 0, items.size()-1);
        SendMessageW(list, LB_SETCURSEL, chosen, 0);
        // Initial population can precede sizing. A zero-height list scrolls
        // past the selected item when it tries to make it visible.
        SendMessageW(list, LB_SETTOPINDEX, chosen, 0);
    }
}

int Panel::selection(int id) const { return static_cast<int>(SendMessageW(control(id), LB_GETCURSEL, 0, 0)); }

bool Panel::drawItem(const DRAWITEMSTRUCT &item) {
    if (item.CtlType != ODT_LISTBOX) return false;
    if (!ready || !cx || !cy || item.itemID == static_cast<UINT>(-1)) return true;
    PaintPass pass(*this);
    if (!pass.started) return true;
    const auto &r = item.rcItem;
    RECT client{}, area{};
    GetClientRect(item.hwndItem, &client);
    if (!IntersectRect(&area, &r, &client)) return true;
    const auto inset = native::themed_list_box::contentInset(item.hwndItem);
    const float y = r.top / sy(), h = (r.bottom-r.top) / sy(), w = (client.right-inset) / sx();
    const bool selected = (item.itemState & ODS_SELECTED) != 0;
    renderer.draw(item.hDC, area, sx(), sy(), [&](auto &target, auto &write) {
        Surface2D s(target, write);
        s.clear(selected ? colors.selected : colors.well);
        if (selected) s.box(0, y, 3, h, colors.accent);
        s.line(0, y+h-.5f, w, y+h-.5f, colors.line, 1);
        row(s, item, y, w, h);
    });
    rowPhoto(item);
    if ((item.itemState & ODS_FOCUS) && !(item.itemState & ODS_NOFOCUSRECT)) {
        RECT focus = r; focus.right -= inset;
        InflateRect(&focus, -3, -2); DrawFocusRect(item.hDC, &focus);
    }
    return true;
}

namespace {
struct Picker final : Panel {
    enum { List = 9250, Select, Cancel };
    const std::vector<Option> &items;
    const std::wstring subtitle;
    int current, result = -1;
    bool readOnly;
    const int rowHeight;

    Picker(const std::wstring &scheme, const std::wstring &heading, const std::wstring &description,
           const std::vector<Option> &options, int index, bool credits, int rh)
        : Panel({}, scheme, 600, 174 + std::clamp<int>(options.size(), 2, 384/rh)*rh),
          items(options), subtitle(description), current(index), readOnly(credits), rowHeight(rh) {
        title = heading;
    }
    void setup() override {
        addList(List, title.c_str());
        std::vector<std::wstring> labels;
        for (const auto &i : items) labels.push_back(joined({i.title, i.detail, i.note, i.badge}));
        fillList(List, labels, current);
        initial = List;
    }
    void arrange() override {
        placeList(List, {26, 96, width-52, height-174}, rowHeight);
        if (!readOnly) button(Cancel, L"Cancel", {width-270, height-62, 108, 40});
        button(Select, readOnly ? L"Close" : L"Select", {width-150, height-62, 126, 40}, Look::Primary);
    }
    void row(Surface2D &s, const DRAWITEMSTRUCT &item, float y, float w, float h) override {
        if (item.itemID >= items.size()) return;
        const auto &i = items[item.itemID];
        const bool chosen = !readOnly && item.itemID == static_cast<unsigned>(current);
        const float offset = i.badge.empty() ? 0.f : 108.f;
        s.text(16, y+(h <= 48 ? h/2 : 19), i.title, 16, colors.text, true, DWRITE_TEXT_ALIGNMENT_LEADING,
               w-56-offset, 14);
        if (!i.badge.empty())
            s.text(w-40, y+19, i.badge, 13, colors.accent, true, DWRITE_TEXT_ALIGNMENT_TRAILING, 108);
        if (chosen) symbol(s, Icon::Check, w-18, y+h/2, colors.accent, colors.well);
        s.text(16, y+41, i.detail, 14, colors.muted, false, DWRITE_TEXT_ALIGNMENT_LEADING, w-50);
        s.text(16, y+63, i.note, 13, colors.muted, false, DWRITE_TEXT_ALIGNMENT_LEADING, w-34);
    }
    void draw(Surface2D &s) override {
        s.text(24, 34, title, 26, colors.text, true, DWRITE_TEXT_ALIGNMENT_LEADING, width-90);
        s.text(24, 69, subtitle, 15, colors.muted, false, DWRITE_TEXT_ALIGNMENT_LEADING, width-48);
        s.box(24, 94, width-48, height-170, colors.well, 6, colors.line);
    }
    void command(int id, int notification) override {
        if (id == Select || id == IDOK || (id == List && notification == LBN_DBLCLK)) {
            result = selection(List);
            DestroyWindow(window);
        } else if (id == Cancel) DestroyWindow(window);
    }
};
}

int choose(HWND owner, const std::wstring &palette, const std::wstring &title,
           const std::wstring &subtitle, const std::vector<Option> &options, int current, bool readOnly) {
    if (options.empty()) return -1;
    int rh = 44;
    for (const auto &i : options) rh = std::max(rh, !i.note.empty() ? 82 : !i.detail.empty() ? 62 : 44);
    Picker picker(palette, title, subtitle, options, current, readOnly, rh);
    picker.open(owner);
    return picker.result;
}

void credits(HWND owner, const std::wstring &palette, const Release &release) {
    std::vector<Option> people;
    for (const auto &a : release.authors) people.push_back({a, {}, {}, {}});
    if (people.empty()) people.push_back({L"No creator listed in VPS", L"Check the original release for credits.", {}, {}});
    choose(owner, palette, L"Creator credits", joined({release.title, release.description()}), people, 0, true);
}
} // namespace kiki::gadget_app::vps_ui
