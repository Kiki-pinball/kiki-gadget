#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "platform/windows/style/FormSurface.h"
#include "../style/Style.h"
#include <windows.h>

#include "ChoiceDialogDetail.h"
#include "../style/Surface.h"
#include "modules/workspace/shell/ThemedListBox.h"

namespace kiki::native::choice::detail {

void drawHeader(const DRAWITEMSTRUCT &draw, const Context &context) {
    const auto colors = ui_style::surface_style::colors(tool_theme::forDialog(context.theme));
    if (ui_style::drawControl(draw.hDC, draw.rcItem, context.dpi, context.theme.background,
        [&](auto &s, float width, float height) {
            const bool compact = height < 64 || context.reviewSubtitle.empty();
            if (!compact) ui_style::setup::tile(s, ui_style::setup::Mark::Folder, 50, height/2, colors, 42);
            const float left = compact ? 27 : 84;
            s.text(left, compact ? height/2 : height/2-12, context.instruction,
                   height < 40 ? 17 : ui_style::font::headingPixels, colors.text, true,
                   DWRITE_TEXT_ALIGNMENT_LEADING, width-left-26, 15);
            if (!compact)
                s.text(left, height/2+14, context.reviewSubtitle, ui_style::surface_style::secondary,
                       colors.muted, false, DWRITE_TEXT_ALIGNMENT_LEADING, width-left-26, 13);
        })) return;
    const auto saved = SaveDC(draw.hDC);
    FillRect(draw.hDC, &draw.rcItem, context.background);
    SetBkMode(draw.hDC, TRANSPARENT);
    SetTextColor(draw.hDC, context.theme.text);
    SelectObject(draw.hDC, context.titleFont);
    RECT bounds = draw.rcItem;
    bounds.left += pixels(context.dpi, 28);
    DrawTextW(draw.hDC, context.instruction.c_str(), -1, &bounds,
              DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    RestoreDC(draw.hDC, saved);
}

const Item *itemForControl(const Context *context, int controlId) {
    if (!context || !context->items) return nullptr;
    const int index = controlId - kFirstChoiceControl;
    if (index < 0 || static_cast<std::size_t>(index) >= context->items->size())
        return nullptr;
    return &(*context->items)[static_cast<std::size_t>(index)];
}

void drawChoiceButton(const DRAWITEMSTRUCT *draw, const Context *context) {
    const Item *item = itemForControl(context, static_cast<int>(draw->CtlID));
    if (!item) return;
    const int saved = SaveDC(draw->hDC);
    HBRUSH background=CreateSolidBrush(context->theme.background);
    FillRect(draw->hDC,&draw->rcItem,background);DeleteObject(background);
    const bool pressed = (draw->itemState & ODS_SELECTED) != 0;
    const bool disabled = item->requiresVerification && !context->verified;
    const bool preferred = !disabled && item->id == context->defaultItemId;
    const auto colors = ui_style::surface_style::colors(tool_theme::forDialog(context->theme));
    const auto fill = pressed && !disabled ? colors.group : preferred ? colors.selected : colors.well;
    const auto edge = preferred ? colors.accent : colors.line;
    const auto ink = disabled ? colors.muted : colors.text;
    const ui_style::form::ChoiceIcon icon{context->geometry.compact ? std::nullopt : item->mark,
        colors, preferred, true};
    if (ui_style::form::choice(*draw, context->dpi, item->title, item->detail,
            context->theme.background, fill, edge, ink, colors.muted, context->geometry.compact,
            disabled ? nullptr : &icon)) {
        RestoreDC(draw->hDC, saved);
        return;
    }
    ui_style::fillSurface(draw->hDC, draw->rcItem, fill, edge,
                          pixels(context->dpi, ui_style::card::corner));

    SetBkMode(draw->hDC, TRANSPARENT);
    SetTextColor(draw->hDC, ink);
    SelectObject(draw->hDC, context->bodyFont);
    RECT title = draw->rcItem;
    title.left += pixels(context->dpi, ui_style::card::padding);
    title.right -= pixels(context->dpi, ui_style::card::padding);
    title.top += pixels(context->dpi, context->geometry.compact ? 4 : 10);
    title.bottom = title.top + pixels(context->dpi, context->geometry.compact ? 19 : 23);
    DrawTextW(draw->hDC, item->title.c_str(), -1, &title,
              DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    SetTextColor(draw->hDC, colors.muted);
    SelectObject(draw->hDC, context->detailFont);
    RECT detail = title;
    detail.top = title.bottom + pixels(context->dpi, 2);
    detail.bottom = draw->rcItem.bottom -
                    pixels(context->dpi, context->geometry.compact ? 3 : 7);
    DrawTextW(draw->hDC, item->detail.c_str(), -1, &detail,
              DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);

    if (draw->itemState & ODS_FOCUS) {
        RECT focus = draw->rcItem;
        InflateRect(&focus, -pixels(context->dpi, ui_style::button::focusInset),
                    -pixels(context->dpi, ui_style::button::focusInset));
        DrawFocusRect(draw->hDC, &focus);
    }
    RestoreDC(draw->hDC, saved);
}

void drawChoiceRow(const DRAWITEMSTRUCT *draw, const Context *context) {
    if (draw->itemID == static_cast<UINT>(-1)) return;
    const auto index = SendMessageW(draw->hwndItem, LB_GETITEMDATA, draw->itemID, 0);
    if (index < 0 || static_cast<std::size_t>(index) >= context->items->size()) return;
    DRAWITEMSTRUCT card = *draw;
    card.CtlID = kFirstChoiceControl + static_cast<int>(index);
    card.rcItem.right -= themed_list_box::contentInset(draw->hwndItem);
    HBRUSH brush = CreateSolidBrush(context->theme.background);
    FillRect(draw->hDC, &draw->rcItem, brush); DeleteObject(brush);
    InflateRect(&card.rcItem, -pixels(context->dpi, 2), -pixels(context->dpi, 2));
    Context colors = *context;
    colors.defaultItemId = draw->itemState & ODS_SELECTED ? (*context->items)[index].id : 0;
    card.itemState &= ~ODS_SELECTED; // selected list row uses the normal primary face
    drawChoiceButton(&card, &colors);
}

}  // namespace kiki::native::choice::detail
