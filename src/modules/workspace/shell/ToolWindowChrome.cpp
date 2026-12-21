#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "platform/windows/style/FormSurface.h"
#include "ToolWindowChrome.h"
#include "platform/windows/BufferedWindowPaint.h"
#include "platform/windows/style/Surface.h"
#include "platform/windows/style/Style.h"
#include "ToolWindowFont.h"
#include "ThemedListBox.h"
#include "platform/windows/CheckBoxStyle.h"

#include "platform/windows/CustomWindowChrome.h"
#include "platform/windows/dialogs/TextInputStyle.h"

#include <commctrl.h>
#include <uxtheme.h>
#include <windowsx.h>

#include <algorithm>
#include <cwchar>
#include <iterator>
#include <memory>

namespace ui_style = kiki::native::ui_style;

namespace kiki::native::tool_chrome {
namespace {

constexpr UINT_PTR kUiFontSubclass = 3;

LRESULT CALLBACK uiFontSubclass(HWND control, UINT message, WPARAM wParam,
                                LPARAM lParam, UINT_PTR id,
                                DWORD_PTR refData) {
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(control, uiFontSubclass, id);
        if (refData) DeleteObject(reinterpret_cast<HFONT>(refData));
    }
    return DefSubclassProc(control, message, wParam, lParam);
}

HFONT createControlFont(HWND control) {
    return ui_style::createControlFont(dpi_scaling::forWindow(control));
}

bool hasClass(HWND control, const wchar_t *className) {
    wchar_t actual[32]{};
    GetClassNameW(control, actual, static_cast<int>(std::size(actual)));
    return _wcsicmp(actual, className) == 0;
}

/* Header glyphs are stroked with round caps and joins: a cosmetic pen's flat
 * caps chop the pin's diagonals and the minimize dash square at every DPI,
 * which reads as cut off once the strokes are more than a pixel wide. */
HPEN createGlyphPen(HWND control, COLORREF color) {
    LOGBRUSH brush{BS_SOLID, color, 0};
    return ExtCreatePen(PS_GEOMETRIC | PS_SOLID | PS_ENDCAP_ROUND | PS_JOIN_ROUND,
                        static_cast<DWORD>(scaled(control, 2)), &brush, 0, nullptr);
}

void drawPinGlyph(const DRAWITEMSTRUCT *item, bool pinned, COLORREF color) {
    const int cx = (item->rcItem.left + item->rcItem.right) / 2;
    const int cy = (item->rcItem.top + item->rcItem.bottom) / 2;
    HPEN iconPen = createGlyphPen(item->hwndItem, color);
    HGDIOBJ previousPen = SelectObject(item->hDC, iconPen);
    if (pinned) {
        const int head = scaled(item->hwndItem, 7);
        MoveToEx(item->hDC, cx - head, cy - scaled(item->hwndItem, 6),
                 nullptr);
        LineTo(item->hDC, cx + head, cy - scaled(item->hwndItem, 6));
        MoveToEx(item->hDC, cx - scaled(item->hwndItem, 4),
                 cy - scaled(item->hwndItem, 10), nullptr);
        LineTo(item->hDC, cx - scaled(item->hwndItem, 4),
               cy - scaled(item->hwndItem, 2));
        LineTo(item->hDC, cx + scaled(item->hwndItem, 4),
               cy - scaled(item->hwndItem, 2));
        LineTo(item->hDC, cx + scaled(item->hwndItem, 4),
               cy - scaled(item->hwndItem, 10));
        MoveToEx(item->hDC, cx, cy - scaled(item->hwndItem, 2), nullptr);
        LineTo(item->hDC, cx, cy + scaled(item->hwndItem, 10));
    } else {
        MoveToEx(item->hDC, cx - scaled(item->hwndItem, 6),
                 cy - scaled(item->hwndItem, 7), nullptr);
        LineTo(item->hDC, cx + scaled(item->hwndItem, 6),
               cy + scaled(item->hwndItem, 5));
        MoveToEx(item->hDC, cx + scaled(item->hwndItem, 3),
                 cy - scaled(item->hwndItem, 9), nullptr);
        LineTo(item->hDC, cx + scaled(item->hwndItem, 9),
               cy - scaled(item->hwndItem, 3));
        LineTo(item->hDC, cx + scaled(item->hwndItem, 3),
               cy + scaled(item->hwndItem, 3));
        MoveToEx(item->hDC, cx - scaled(item->hwndItem, 3),
                 cy + scaled(item->hwndItem, 3), nullptr);
        LineTo(item->hDC, cx - scaled(item->hwndItem, 9),
               cy + scaled(item->hwndItem, 9));
    }
    SelectObject(item->hDC, previousPen);
    DeleteObject(iconPen);
}

void drawCloseGlyph(const DRAWITEMSTRUCT *item, COLORREF color) {
    HPEN iconPen = createGlyphPen(item->hwndItem, color);
    HGDIOBJ previousPen = SelectObject(item->hDC, iconPen);
    const int inset = scaled(item->hwndItem, 11);
    const RECT &bounds = item->rcItem;
    MoveToEx(item->hDC, bounds.left + inset, bounds.top + inset, nullptr);
    LineTo(item->hDC, bounds.right - inset, bounds.bottom - inset);
    MoveToEx(item->hDC, bounds.right - inset, bounds.top + inset, nullptr);
    LineTo(item->hDC, bounds.left + inset, bounds.bottom - inset);
    SelectObject(item->hDC, previousPen);
    DeleteObject(iconPen);
}

void drawMinimizeGlyph(const DRAWITEMSTRUCT *item, COLORREF color) {
    HPEN iconPen = createGlyphPen(item->hwndItem, color);
    HGDIOBJ previousPen = SelectObject(item->hDC, iconPen);
    const int inset = scaled(item->hwndItem, 11);
    const int cy = (item->rcItem.top + item->rcItem.bottom) / 2;
    MoveToEx(item->hDC, item->rcItem.left + inset, cy, nullptr);
    LineTo(item->hDC, item->rcItem.right - inset, cy);
    SelectObject(item->hDC, previousPen);
    DeleteObject(iconPen);
}

void fillShape(HDC device, const RECT &bounds, COLORREF fill, COLORREF edge,
               int radius, bool circular) {
    ui_style::fillSurface(device, bounds, fill, edge, radius, circular);
}

}  // namespace

ThemeBrushes::ThemeBrushes(const tool_theme::Theme &theme) {
    setTheme(theme);
}

ThemeBrushes::~ThemeBrushes() {
    if (background_) DeleteObject(background_);
    if (panel_) DeleteObject(panel_);
}

bool ThemeBrushes::update(std::wstring_view palette) {
    return updatePalette(palette, tool_theme::forPalette(palette));
}

bool ThemeBrushes::updateDialog(std::wstring_view palette) {
    return updatePalette(palette, ui_style::surface_style::dialog::theme(tool_theme::forPalette(palette)));
}

bool ThemeBrushes::updatePalette(std::wstring_view palette, const tool_theme::Theme &theme) {
    if (background_ && panel_ && !palette_.empty() && palette_ == palette && theme_.accent == theme.accent)
        return false;
    palette_.assign(palette);
    setTheme(theme);
    return true;
}

void ThemeBrushes::setTheme(const tool_theme::Theme &theme) {
    theme_ = theme;
    if (background_) DeleteObject(background_);
    if (panel_) DeleteObject(panel_);
    background_ = CreateSolidBrush(theme_.background);
    panel_ = CreateSolidBrush(theme_.panel);
}

HWND addChild(HWND parent, HINSTANCE instance, const wchar_t *kind,
              const wchar_t *text, DWORD style, int id) {
    if (_wcsicmp(kind, L"BUTTON") == 0) {
        const DWORD buttonType = style & BS_TYPEMASK;
        if (buttonType == BS_PUSHBUTTON || buttonType == BS_DEFPUSHBUTTON)
            style = (style & ~BS_TYPEMASK) | BS_OWNERDRAW;
    }
    /* A report list must not paint over its own column header, or every
     * body repaint shows one frame with the header blanked. */
    if (_wcsicmp(kind, WC_LISTVIEWW) == 0) style |= WS_CLIPCHILDREN;
    /* Only an owner-drawn combo honors a field height, and its list rows
     * are painted by drawComboItem in the theme. */
    if (_wcsicmp(kind, WC_COMBOBOXW) == 0) {
        style |= CBS_OWNERDRAWFIXED | CBS_HASSTRINGS;
        if ((style & CBS_DROPDOWNLIST) == CBS_DROPDOWN) style |= WS_CLIPCHILDREN;
    }
    /* An edit created with WS_BORDER clears the bit at once and paints a
     * window-frame-coloured line inside its client area for the rest of its
     * life, which no later style change removes. The shared input style
     * draws a single-line field's frame, so the control gets no border. */
    if (_wcsicmp(kind, L"EDIT") == 0 && !(style & ES_MULTILINE)) style &= ~WS_BORDER;
    HWND child = CreateWindowExW(
        0, kind, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 10, 10, parent,
        reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), instance,
        nullptr);
    if (!child) return nullptr;
    applyControlFont(child);
    SetWindowTheme(child, L"DarkMode_Explorer", nullptr);
    text_input_style::apply(child);
    if (_wcsicmp(kind, L"EDIT") == 0) {
        if (style & ES_MULTILINE) text_input_style::useSlimScrollBar(child);
        text_input_style::setTheme(child, rememberedTheme(parent));
    }
    if (_wcsicmp(kind, L"LISTBOX") == 0)
        themed_list_box::apply(child, rememberedTheme(parent));
    if (_wcsicmp(kind, WC_COMBOBOXW) == 0) {
        text_input_style::applyToEditableComboBox(child);
        applyComboTheme(child, rememberedTheme(parent));
    }
    if (_wcsicmp(kind, L"BUTTON") == 0) {
        const DWORD buttonType = style & BS_TYPEMASK;
        if (buttonType == BS_CHECKBOX || buttonType == BS_AUTOCHECKBOX ||
            buttonType == BS_3STATE || buttonType == BS_AUTO3STATE)
            applyCheckBoxTheme(child, rememberedTheme(parent));
    }
    return child;
}

namespace {
// A theme lives exactly as long as its window. A new dialog can reuse the
// same HWND without inheriting a palette left behind by a previous dialog.
LRESULT CALLBACK windowTheme(HWND window, UINT message, WPARAM wp, LPARAM lp,
                             UINT_PTR id, DWORD_PTR data) {
    if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(window, windowTheme, id);
        delete reinterpret_cast<tool_theme::Theme *>(data);
    }
    return DefSubclassProc(window, message, wp, lp);
}

tool_theme::Theme *localTheme(HWND window) {
    DWORD_PTR data = 0;
    return GetWindowSubclass(window, windowTheme, 1, &data)
        ? reinterpret_cast<tool_theme::Theme *>(data) : nullptr;
}
}  // namespace

void rememberTheme(HWND window, const tool_theme::Theme &theme) {
    if (!window || GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId()) return;
    if (auto *current = localTheme(window)) {
        *current = theme;
        return;
    }
    auto copy = std::make_unique<tool_theme::Theme>(theme);
    if (SetWindowSubclass(window, windowTheme, 1, reinterpret_cast<DWORD_PTR>(copy.get())))
        copy.release();
}

tool_theme::Theme rememberedTheme(HWND window, const tool_theme::Theme &fallback) {
    // GetParent follows both a child control's parent and a popup's owner.
    while (window && GetWindowThreadProcessId(window, nullptr) == GetCurrentThreadId()) {
        if (const auto *current = localTheme(window)) return *current;
        window = GetParent(window);
    }
    return fallback;
}

void applyControlFont(HWND control) {
    if (!control) return;
    HFONT next = createControlFont(control);
    if (!next) return;
    DWORD_PTR previous = 0;
    GetWindowSubclass(control, uiFontSubclass, kUiFontSubclass, &previous);
    if (!SetWindowSubclass(control, uiFontSubclass, kUiFontSubclass,
                           reinterpret_cast<DWORD_PTR>(next))) {
        DeleteObject(next);
        return;
    }
    SendMessageW(control, WM_SETFONT, reinterpret_cast<WPARAM>(next), TRUE);
    text_input_style::apply(control);
    if (previous) DeleteObject(reinterpret_cast<HFONT>(previous));
}

void refreshChildFonts(HWND parent) {
    if (!parent) return;
    EnumChildWindows(parent, [](HWND child, LPARAM) -> BOOL {
        applyControlFont(child);
        if (hasClass(child, WC_COMBOBOXW)) {
            SendMessageW(child, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1),
                         scaled(child, ui_style::field::height));
            SendMessageW(child, CB_SETITEMHEIGHT, 0, scaled(child, ui_style::field::rowHeight));
        }
        return TRUE;
    }, 0);
}

void roundChildWindow(HWND child, int logicalRadius) {
    if (!child) return;
    RECT client{};
    GetWindowRect(child, &client);
    OffsetRect(&client, -client.left, -client.top);
    const int radius = scaled(child, logicalRadius);
    HRGN region = CreateRoundRectRgn(0, 0, client.right + 1,
                                     client.bottom + 1, radius, radius);
    if (!SetWindowRgn(child, region, TRUE)) DeleteObject(region);
}

namespace {

bool drawListHeader(HWND list, LPARAM lParam, const tool_theme::Theme &theme,
                    LRESULT *result);

constexpr UINT_PTR kListHeaderSubclass = 1;

void paintListBorder(HWND list, HDC dc, const tool_theme::Theme &theme) {
    RECT bounds{};
    GetClientRect(list, &bounds);
    HPEN pen = CreatePen(PS_SOLID, 1, theme.edge);
    auto previousPen = SelectObject(dc, pen);
    auto previousBrush = SelectObject(dc, GetStockObject(HOLLOW_BRUSH));
    const int radius = scaled(list, ui_style::field::corner);
    RoundRect(dc, 0, 0, bounds.right, bounds.bottom, radius, radius);
    SelectObject(dc, previousBrush);
    SelectObject(dc, previousPen);
    DeleteObject(pen);
}

/* The ListView consumes its header's NM_CUSTOMDRAW instead of forwarding it
 * to the tool window, so the header painter has to sit on the list itself.
 * refData owns a Theme copy that applyListTheme refreshes in place. */
LRESULT CALLBACK listHeaderSubclass(HWND list, UINT message, WPARAM wParam,
                                    LPARAM lParam, UINT_PTR id,
                                    DWORD_PTR refData) {
    auto *theme = reinterpret_cast<tool_theme::Theme *>(refData);
    if (message == WM_NOTIFY) {
        LRESULT result = 0;
        if (drawListHeader(list, lParam, *theme, &result)) return result;
    } else if (message == WM_PAINT || message == WM_PRINTCLIENT) {
        const auto result = DefSubclassProc(list, message, wParam, lParam);
        HDC dc = message == WM_PRINTCLIENT ? reinterpret_cast<HDC>(wParam) : GetDC(list);
        if (dc) {
            paintListBorder(list, dc, *theme);
            if (message == WM_PAINT) ReleaseDC(list, dc);
        }
        return result;
    } else if (message == WM_SIZE) {
        const auto result = DefSubclassProc(list, message, wParam, lParam);
        roundChildWindow(list, ui_style::field::corner);
        return result;
    } else if (message == WM_NCDESTROY) {
        RemoveWindowSubclass(list, listHeaderSubclass, id);
        delete theme;
    }
    return DefSubclassProc(list, message, wParam, lParam);
}

}  // namespace

void applyListTheme(HWND list, const tool_theme::Theme &theme) {
    if (!list) return;
    /* The shared shell buffers the parent but clips child HWNDs. Let the
     * report view buffer its own rows now that top-level tools deliberately
     * avoid WS_EX_COMPOSITED. */
    ListView_SetExtendedListViewStyleEx(list, LVS_EX_DOUBLEBUFFER,
                                       LVS_EX_DOUBLEBUFFER);
    ListView_SetBkColor(list, theme.panel);
    ListView_SetTextBkColor(list, theme.panel);
    ListView_SetTextColor(list, theme.text);
    DWORD_PTR refData = 0;
    if (GetWindowSubclass(list, listHeaderSubclass, kListHeaderSubclass,
                          &refData))
        *reinterpret_cast<tool_theme::Theme *>(refData) = theme;
    else
        SetWindowSubclass(list, listHeaderSubclass, kListHeaderSubclass,
                          reinterpret_cast<DWORD_PTR>(
                              new tool_theme::Theme(theme)));
    if (HWND header = ListView_GetHeader(list))
        InvalidateRect(header, nullptr, TRUE);
    roundChildWindow(list, ui_style::field::corner);
    InvalidateRect(list, nullptr, FALSE);
}

namespace {

bool drawListHeader(HWND list, LPARAM lParam, const tool_theme::Theme &theme,
                    LRESULT *result) {
    const auto *notice = reinterpret_cast<const NMHDR *>(lParam);
    HWND header = list ? ListView_GetHeader(list) : nullptr;
    if (!header || notice->hwndFrom != header ||
        notice->code != NM_CUSTOMDRAW)
        return false;
    auto *draw = reinterpret_cast<NMCUSTOMDRAW *>(lParam);
    if (draw->dwDrawStage == CDDS_PREPAINT) {
        /* Paint the strip once, including the space past the last column
         * that the item stage never visits. */
        HBRUSH fill = CreateSolidBrush(theme.button);
        FillRect(draw->hdc, &draw->rc, fill);
        DeleteObject(fill);
        HPEN divider = CreatePen(PS_SOLID, 1, theme.edge);
        HGDIOBJ previousPen = SelectObject(draw->hdc, divider);
        MoveToEx(draw->hdc, draw->rc.left, draw->rc.bottom - 1, nullptr);
        LineTo(draw->hdc, draw->rc.right, draw->rc.bottom - 1);
        SelectObject(draw->hdc, previousPen);
        DeleteObject(divider);
        *result = CDRF_NOTIFYITEMDRAW | CDRF_NOTIFYPOSTPAINT;
        return true;
    }
    if (draw->dwDrawStage == CDDS_POSTPAINT) {
        // Windows paints unused header space after PREPAINT. Cover that tail
        // after its default pass, including when columns have been reordered.
        RECT tail{};
        GetClientRect(header, &tail);
        for (int index = 0; index < Header_GetItemCount(header); ++index) {
            RECT column{};
            Header_GetItemRect(header, index, &column);
            tail.left = std::max(tail.left, column.right);
        }
        if (tail.left < tail.right) {
            HBRUSH fill = CreateSolidBrush(theme.button);
            FillRect(draw->hdc, &tail, fill);
            DeleteObject(fill);
            RECT edge = tail;
            edge.top = edge.bottom - 1;
            fill = CreateSolidBrush(theme.edge);
            FillRect(draw->hdc, &edge, fill);
            DeleteObject(fill);
        }
        *result = CDRF_DODEFAULT;
        return true;
    }
    if (draw->dwDrawStage != CDDS_ITEMPREPAINT) return false;
    wchar_t text[128]{};
    HDITEMW item{};
    item.mask = HDI_TEXT;
    item.pszText = text;
    item.cchTextMax = static_cast<int>(std::size(text));
    Header_GetItem(header, static_cast<int>(draw->dwItemSpec), &item);
    /* The header does not fill rc for item stages; ask for the bounds. */
    RECT bounds{};
    Header_GetItemRect(header, static_cast<int>(draw->dwItemSpec), &bounds);
    bounds.bottom -= 1;
    HBRUSH fill = CreateSolidBrush(theme.button);
    FillRect(draw->hdc, &bounds, fill);
    DeleteObject(fill);
    HPEN divider = CreatePen(PS_SOLID, 1, theme.edge);
    HGDIOBJ previousPen = SelectObject(draw->hdc, divider);
    const int inset = scaled(header, 5);
    MoveToEx(draw->hdc, bounds.right - 1, bounds.top + inset, nullptr);
    LineTo(draw->hdc, bounds.right - 1, bounds.bottom - inset);
    SelectObject(draw->hdc, previousPen);
    DeleteObject(divider);
    HFONT font = reinterpret_cast<HFONT>(SendMessageW(header, WM_GETFONT, 0, 0));
    HGDIOBJ previousFont = font ? SelectObject(draw->hdc, font) : nullptr;
    SetBkMode(draw->hdc, TRANSPARENT);
    SetTextColor(draw->hdc, theme.muted);
    bounds.left += scaled(header, 6);
    bounds.right -= scaled(header, 6);
    DrawTextW(draw->hdc, text, -1, &bounds,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS |
                  DT_NOPREFIX);
    if (previousFont) SelectObject(draw->hdc, previousFont);
    *result = CDRF_SKIPDEFAULT;
    return true;
}

}  // namespace

namespace {

constexpr UINT_PTR kComboFaceSubclass = 2;

bool editableCombo(HWND combo) {
    return (GetWindowLongPtrW(combo, GWL_STYLE) & CBS_DROPDOWNLIST) == CBS_DROPDOWN;
}

// Windows sizes the native edit for its stock arrow and top-aligns its text.
// Fit that same edit to the shared face without replacing selection or input.
void layoutComboEdit(HWND combo) {
    if (!editableCombo(combo)) return;
    COMBOBOXINFO info{};
    info.cbSize = sizeof(info);
    if (!GetComboBoxInfo(combo, &info) || !info.hwndItem) return;
    RECT face{};
    GetClientRect(combo, &face);
    const int height = text_input_style::fontHeight(info.hwndItem);
    const int left = scaled(combo, ui_style::field::border);
    const int width = face.right - left - scaled(combo, ui_style::form::arrowWidth);
    if (width > 0 && height > 0 && height <= face.bottom)
        SetWindowPos(info.hwndItem, nullptr, left, (face.bottom - height) / 2, width, height,
                     SWP_NOZORDER | SWP_NOACTIVATE);
}

void paintComboFace(HWND combo, HDC device, const tool_theme::Theme &theme) {
    RECT client{};
    GetClientRect(combo, &client);
    const bool enabled = IsWindowEnabled(combo) != FALSE;
    const HWND focus = GetFocus();
    const bool active = enabled && (focus == combo || IsChild(combo, focus) ||
                                    ComboBox_GetDroppedState(combo));
    std::wstring text;
    const int selected = editableCombo(combo) ? CB_ERR : ComboBox_GetCurSel(combo);
    const int length = selected >= 0
        ? ComboBox_GetLBTextLen(combo, selected) : 0;
    if (length > 0) {
        text.resize(static_cast<size_t>(length) + 1);
        ComboBox_GetLBText(combo, selected, text.data());
        text.resize(static_cast<size_t>(length));
    }
    if (ui_style::drawControl(device, client, GetDpiForWindow(combo), theme.background,
        [&](auto &s, float w, float h) {
            constexpr float pad = ui_style::field::paddingX;
            constexpr float arrow = ui_style::form::arrowWidth;
            const auto ink = enabled ? theme.text : theme.muted;
            s.box(.5f, .5f, w-1, h-1, enabled ? theme.panel : theme.well,
                  ui_style::form::corner, active ? theme.accent : theme.edge);
            s.text(pad, h/2, text, ui_style::surface_style::secondary, ink, false,
                   DWRITE_TEXT_ALIGNMENT_LEADING, w-pad-arrow);
            const float x = w-arrow/2, y = h/2;
            s.line(x-4, y-2, x, y+2, ink);
            s.line(x, y+2, x+4, y-2, ink);
        })) return;
    HBRUSH backdrop = CreateSolidBrush(theme.background);
    FillRect(device, &client, backdrop);
    DeleteObject(backdrop);
    fillShape(device, client, enabled ? theme.panel : theme.well,
              active ? theme.accent : theme.edge, scaled(combo, ui_style::field::corner), false);

    const int chevronWidth = scaled(combo, ui_style::form::arrowWidth);
    HFONT font = GetWindowFont(combo);
    HGDIOBJ previousFont = font ? SelectObject(device, font) : nullptr;
    SetBkMode(device, TRANSPARENT);
    SetTextColor(device, enabled ? theme.text : theme.muted);
    RECT textBounds{client.left + scaled(combo, ui_style::field::paddingX), client.top,
                    client.right - chevronWidth, client.bottom};
    DrawTextW(device, text.c_str(), -1, &textBounds,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS |
                  DT_NOPREFIX);
    if (previousFont) SelectObject(device, previousFont);

    const int cx = client.right - chevronWidth / 2;
    const int cy = (client.top + client.bottom) / 2;
    const int arm = scaled(combo, 5);
    HPEN pen = CreatePen(PS_SOLID, scaled(combo, 2),
                         enabled ? theme.muted : theme.edge);
    HGDIOBJ previousPen = SelectObject(device, pen);
    MoveToEx(device, cx - arm, cy - arm / 2, nullptr);
    LineTo(device, cx, cy + arm / 2 + 1);
    LineTo(device, cx + arm + 1, cy - arm / 2 - 1);
    SelectObject(device, previousPen);
    DeleteObject(pen);
}

LRESULT CALLBACK comboFaceSubclass(HWND combo, UINT message, WPARAM wParam,
                                   LPARAM lParam, UINT_PTR id,
                                   DWORD_PTR refData) {
    auto *theme = reinterpret_cast<tool_theme::Theme *>(refData);
    switch (message) {
        case WM_DPICHANGED_AFTERPARENT: {
            const auto result = DefSubclassProc(combo, message, wParam, lParam);
            applyComboTheme(combo, *theme);
            return result;
        }
        case WM_SIZE:
        case WM_SETFONT:
        case CB_SETITEMHEIGHT: {
            const auto result = DefSubclassProc(combo, message, wParam, lParam);
            layoutComboEdit(combo);
            return result;
        }
        case WM_PAINT: {
            PAINTSTRUCT paint{};
            HDC device = BeginPaint(combo, &paint);
            paintComboFace(combo, device, *theme);
            EndPaint(combo, &paint);
            return 0;
        }
        case WM_PRINTCLIENT:
            paintComboFace(combo, reinterpret_cast<HDC>(wParam), *theme);
            return 0;
        case WM_ERASEBKGND:
            return 1;
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
            /* The accent border tracks focus; the control itself only
             * repaints the field. */
            InvalidateRect(combo, nullptr, FALSE);
            break;
        case WM_NCDESTROY:
            RemoveWindowSubclass(combo, comboFaceSubclass, id);
            delete theme;
            break;
    }
    return DefSubclassProc(combo, message, wParam, lParam);
}

}  // namespace

void applyComboTheme(HWND combo, const tool_theme::Theme &theme) {
    if (!combo) return;
    DWORD_PTR refData = 0;
    if (GetWindowSubclass(combo, comboFaceSubclass, kComboFaceSubclass,
                          &refData)) {
        *reinterpret_cast<tool_theme::Theme *>(refData) = theme;
    } else {
        SetWindowSubclass(combo, comboFaceSubclass, kComboFaceSubclass,
                          reinterpret_cast<DWORD_PTR>(
                              new tool_theme::Theme(theme)));
        COMBOBOXINFO info{};
        info.cbSize = sizeof(info);
        if (GetComboBoxInfo(combo, &info) && info.hwndList)
            SetWindowTheme(info.hwndList, L"DarkMode_Explorer", nullptr);
    }
    /* DPI can change after the subclass exists, so refresh both heights on
     * every application rather than only during first-time setup. */
    SendMessageW(combo, CB_SETITEMHEIGHT, static_cast<WPARAM>(-1),
                 scaled(combo, ui_style::field::height));
    SendMessageW(combo, CB_SETITEMHEIGHT, 0, scaled(combo, ui_style::field::rowHeight));
    InvalidateRect(combo, nullptr, FALSE);
}

void applyCheckBoxTheme(HWND checkbox, const tool_theme::Theme &theme) {
    check_box_style::apply(checkbox, {theme.background, theme.panel, theme.buttonPressed,
                                    theme.accent, theme.text, theme.muted});
}

void drawComboItem(const DRAWITEMSTRUCT *item,
                   const tool_theme::Theme &theme) {
    if (item->itemState & ODS_COMBOBOXEDIT) {
        /* The face painter covers the selection field; the control asks
         * for it here when the selection changes outside a WM_PAINT. */
        paintComboFace(item->hwndItem, item->hDC, theme);
        return;
    }
    if (item->itemID == static_cast<UINT>(-1)) {
        ui_style::form::selection(*item, L"", theme);
        return;
    }
    const int length = static_cast<int>(SendMessageW(
        item->hwndItem, CB_GETLBTEXTLEN, item->itemID, 0));
    std::wstring text;
    if (length > 0) {
        text.resize(static_cast<size_t>(length) + 1);
        SendMessageW(item->hwndItem, CB_GETLBTEXT, item->itemID,
                     reinterpret_cast<LPARAM>(text.data()));
        text.resize(static_cast<size_t>(length));
    }
    ui_style::form::selection(*item, text, theme);
}

bool setTextIfChanged(HWND control, const wchar_t *text) {
    if (!control || !text) return false;
    const int length = GetWindowTextLengthW(control);
    std::wstring current(static_cast<size_t>(std::max(0, length)) + 1,
                         L'\0');
    GetWindowTextW(control, current.data(), length + 1);
    current.resize(static_cast<size_t>(std::max(0, length)));
    if (current == text) return false;
    SetWindowTextW(control, text);
    return true;
}

RECT browserBounds(HWND window, RECT client, int footer) {
    const int inset = scaled(window, ui_style::surface_style::tool::browserInset);
    client.left += inset;
    client.top += headerHeight(window) + inset;
    client.right = std::max<LONG>(client.left, client.right - inset);
    client.bottom = std::max<LONG>(client.top, client.bottom - inset - scaled(window, footer));
    return client;
}

void paintHeader(HWND window, HDC device, const RECT &client,
                 const tool_theme::Theme &theme, const wchar_t *title,
                 int titleRightInset) {
    HBRUSH background = CreateSolidBrush(theme.background);
    FillRect(device, &client, background);
    DeleteObject(background);
    SetBkMode(device, TRANSPARENT);
    SetTextColor(device, theme.text);
    RECT header{0, 0, client.right, headerHeight(window)};
    if (ui_style::drawControl(device, header, GetDpiForWindow(window), theme.background,
        [&](auto &s, float w, float h) {
            constexpr int margin = ui_style::surface_style::tool::margin;
            s.text(margin, h/2, title, ui_style::surface_style::launchpad::heading, theme.text,
                   true, DWRITE_TEXT_ALIGNMENT_LEADING, w - titleRightInset - margin);
            s.line(margin, h-.5f, w-margin, h-.5f, theme.edge, 1);
        })) return;
    RECT titleBounds{scaled(window, ui_style::surface_style::tool::margin), 0,
                     client.right - scaled(window, titleRightInset),
                     headerHeight(window)};
    HFONT titleFont = ui_style::createPixelFont(-scaled(window, ui_style::font::toolTitlePixels), FW_SEMIBOLD, ui_style::font::bodyFace);
    HGDIOBJ previousFont = SelectObject(device, titleFont);
    DrawTextW(device, title, -1, &titleBounds,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS |
                  DT_NOPREFIX);
    SelectObject(device, previousFont);
    DeleteObject(titleFont);
    HPEN divider = CreatePen(PS_SOLID, 1, theme.edge);
    HGDIOBJ previousPen = SelectObject(device, divider);
    MoveToEx(device, scaled(window, ui_style::surface_style::tool::margin), headerHeight(window) - 1, nullptr);
    LineTo(device, client.right - scaled(window, ui_style::surface_style::tool::margin),
           headerHeight(window) - 1);
    SelectObject(device, previousPen);
    DeleteObject(divider);
}

void paintBuffered(HWND window,
                   const std::function<void(HDC, const RECT &)> &paint) {
    paintBufferedWindow(window, paint);
}

void drawButton(const DRAWITEMSTRUCT *item, const tool_theme::Theme &theme,
                const tool_theme::ButtonColors &colors, Glyph glyph,
                bool pinned, bool circular) {
    if (glyph != Glyph::Label && glyph != Glyph::Pin && !circular) {
        using Icon = ui_style::WindowGlyph;
        const auto icon = glyph == Glyph::Close ? Icon::Close : glyph == Glyph::Minimize ? Icon::Minimize
            : glyph == Glyph::Restore ? Icon::Restore : Icon::Maximize;
        const bool pressed = (item->itemState & ODS_SELECTED) != 0;
        const auto ink = (item->itemState & ODS_DISABLED) || pressed ? colors.text : theme.text;
        const auto fill = pressed ? colors.fill : theme.background;
        if (ui_style::drawControl(item->hDC, item->rcItem, GetDpiForWindow(item->hwndItem),
                theme.background, [&](auto &s, float w, float h) {
                    if (pressed) s.box(1, 1, w-2, h-2, fill, ui_style::surface_style::launchpad::compactCorner);
                    ui_style::drawWindowGlyph(s, icon, w/2, h/2, ink, fill);
                })) {
            if (owner_draw_button::focusVisible(*item)) {
                RECT focus = item->rcItem;
                const int inset = scaled(item->hwndItem, ui_style::button::focusInset);
                InflateRect(&focus, -inset, -inset);
                DrawFocusRect(item->hDC, &focus);
            }
            return;
        }
    }
    if (glyph == Glyph::Label && ui_style::drawAction(*item, theme.background,
            colors.fill, colors.edge, colors.text, colors.fill == theme.accent, circular)) return;
    HBRUSH backdrop = CreateSolidBrush(theme.background);
    FillRect(item->hDC, &item->rcItem, backdrop);
    DeleteObject(backdrop);
    const int radius = scaled(item->hwndItem, ui_style::button::corner);
    fillShape(item->hDC, item->rcItem, colors.fill, colors.edge, radius,
              circular);
    SetBkMode(item->hDC, TRANSPARENT);
    SetTextColor(item->hDC, colors.text);
    RECT text = item->rcItem;
    if (glyph == Glyph::Pin) {
        drawPinGlyph(item, pinned, colors.text);
    } else if (glyph == Glyph::Close) {
        drawCloseGlyph(item, colors.text);
    } else if (glyph == Glyph::Minimize) {
        drawMinimizeGlyph(item, colors.text);
    } else if (glyph == Glyph::Maximize || glyph == Glyph::Restore) {
        const int saved = SaveDC(item->hDC);
        HPEN pen = CreatePen(PS_SOLID, scaled(item->hwndItem, 1), colors.text);
        SelectObject(item->hDC, pen);
        SelectObject(item->hDC, GetStockObject(HOLLOW_BRUSH));
        RECT box = item->rcItem;
        InflateRect(&box, -scaled(item->hwndItem, 11), -scaled(item->hwndItem, 11));
        if (glyph == Glyph::Restore) {
            const int offset = scaled(item->hwndItem, 3);
            Rectangle(item->hDC, box.left + offset, box.top, box.right, box.bottom - offset);
            box.right -= offset;
            box.top += offset;
        }
        Rectangle(item->hDC, box.left, box.top, box.right, box.bottom);
        RestoreDC(item->hDC, saved);
        DeleteObject(pen);
    } else {
        wchar_t label[128]{};
        GetWindowTextW(item->hwndItem, label,
                       static_cast<int>(std::size(label)));
        HFONT font = GetWindowFont(item->hwndItem);
        HGDIOBJ previousFont = font ? SelectObject(item->hDC, font) : nullptr;
        DrawTextW(item->hDC, label, -1, &text,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        if (previousFont) SelectObject(item->hDC, previousFont);
    }
    if (item->itemState & ODS_FOCUS) {
        InflateRect(&text, -scaled(item->hwndItem, 4),
                    -scaled(item->hwndItem, 4));
        DrawFocusRect(item->hDC, &text);
    }
}

void drawStandardButton(const DRAWITEMSTRUCT *item,
                        const tool_theme::Theme &theme,
                        const HeaderButtons &buttons) {
    if (item->CtlType == ODT_COMBOBOX) {
        drawComboItem(item, theme);
        return;
    }
    const bool pressed = (item->itemState & ODS_SELECTED) != 0;
    const bool disabled = (item->itemState & ODS_DISABLED) != 0;
    const int id = static_cast<int>(item->CtlID);
    const bool windowPinned = pinned(GetParent(item->hwndItem));
    const auto matches = [id](int buttonId) {
        return buttonId && id == buttonId;
    };
    Glyph glyph = Glyph::Label;
    tool_theme::ButtonColors colors =
        tool_theme::standardButton(theme, pressed);
    if (matches(buttons.pin)) {
        glyph = Glyph::Pin;
        colors = tool_theme::pinButton(windowPinned, pressed);
    } else if (matches(buttons.close)) {
        glyph = Glyph::Close;
        colors = tool_theme::closeButton(pressed);
    } else if (matches(buttons.minimize)) {
        glyph = Glyph::Minimize;
        colors = tool_theme::minimizeButton(pressed);
    } else if (matches(buttons.primary)) {
        colors = tool_theme::primaryButton(theme, pressed);
    }
    /* A disabled header icon keeps its glyph so the user still sees what
     * is unavailable. */
    if (disabled) colors = tool_theme::disabledButton();
    drawButton(item, theme, colors, glyph, windowPinned);
}

void drawStandardButton(const DRAWITEMSTRUCT *item,
                        const tool_theme::Theme &theme, int pinId,
                        int closeId) {
    drawStandardButton(item, theme, HeaderButtons{pinId, closeId, 0, 0});
}

LRESULT colorChild(UINT message, WPARAM wParam, LPARAM lParam,
                   const tool_theme::Theme &theme, HBRUSH background,
                   HBRUSH panel) {
    HDC device = reinterpret_cast<HDC>(wParam);
    HWND control = reinterpret_cast<HWND>(lParam);
    /* Read-only and disabled edits report as statics; keep them on the
     * panel so text wells look the same whichever state they are in. */
    text_input_style::setTheme(control, theme);
    themed_list_box::setTheme(control, theme);
    const bool well = message == WM_CTLCOLOREDIT ||
                      message == WM_CTLCOLORLISTBOX ||
                      hasClass(control, L"EDIT");
    SetTextColor(device, theme.text);
    SetBkColor(device, well ? theme.panel : theme.background);
    return reinterpret_cast<LRESULT>(well ? panel : background);
}

}  // namespace kiki::native::tool_chrome
