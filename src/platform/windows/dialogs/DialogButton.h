#pragma once

#include "../style/ControlSurface.h"
#include "../style/Style.h"
#include "DialogTheme.h"
#include "../style/Surface.h"
#include "../DpiScaling.h"

namespace kiki::native {

inline void drawDialogLink(const DRAWITEMSTRUCT &item, const DialogTheme &theme, HFONT font) {
    const int saved=SaveDC(item.hDC);
    HBRUSH background=CreateSolidBrush(theme.background);
    FillRect(item.hDC,&item.rcItem,background);DeleteObject(background);
    LOGFONTW face{};GetObjectW(font,sizeof face,&face);face.lfUnderline=TRUE;
    HFONT underlined=CreateFontIndirectW(&face);SelectObject(item.hDC,underlined);
    SetBkMode(item.hDC,TRANSPARENT);
    SetTextColor(item.hDC,(item.itemState&ODS_DISABLED)?theme.mutedText:theme.text);
    wchar_t caption[256]{};GetWindowTextW(item.hwndItem,caption,256);
    RECT text=item.rcItem;
    DrawTextW(item.hDC,caption,-1,&text,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
    if(item.itemState&ODS_FOCUS)DrawFocusRect(item.hDC,&text);
    RestoreDC(item.hDC,saved);DeleteObject(underlined);
}

// Simple dialog actions share the same palette, rounded face, and focus treatment.
inline void drawDialogButton(const DRAWITEMSTRUCT &item, const DialogTheme &theme,
                             HFONT font, bool primary) {
    const int saved=SaveDC(item.hDC);
    const bool pressed=(item.itemState&ODS_SELECTED)!=0;
    const bool disabled=(item.itemState&ODS_DISABLED)!=0;
    const auto fill = primary ? (pressed ? theme.primaryPressed : theme.primary)
                              : (pressed ? theme.secondaryPressed : theme.secondary);
    const auto edge = primary ? theme.primaryEdge : theme.secondaryEdge;
    const auto ink = disabled ? theme.mutedText : primary ? theme.primaryText : theme.text;
    if (ui_style::drawAction(item, theme.background, fill, edge, ink, primary)) {
        RestoreDC(item.hDC, saved);
        return;
    }
    HBRUSH background=CreateSolidBrush(theme.background);
    FillRect(item.hDC,&item.rcItem,background);DeleteObject(background);
    const UINT dpi=dpi_scaling::forWindow(item.hwndItem);
    ui_style::fillSurface(item.hDC, item.rcItem, fill, edge,
        dpi_scaling::pixels(dpi, ui_style::button::corner));
    if(font)SelectObject(item.hDC,font);
    SetBkMode(item.hDC,TRANSPARENT);
    SetTextColor(item.hDC,ink);
    wchar_t caption[256]{};GetWindowTextW(item.hwndItem,caption,256);
    RECT text=item.rcItem;
    DrawTextW(item.hDC,caption,-1,&text,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
    if(item.itemState&ODS_FOCUS) {
        InflateRect(&text,-dpi_scaling::pixels(dpi,ui_style::button::focusInset),-dpi_scaling::pixels(dpi,ui_style::button::focusInset));
        DrawFocusRect(item.hDC,&text);
    }
    RestoreDC(item.hDC,saved);
}

}  // namespace kiki::native
