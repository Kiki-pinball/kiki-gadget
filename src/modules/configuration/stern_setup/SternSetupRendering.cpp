#include "SternSetupWindowDetail.h"

#include "platform/windows/style/FormSurface.h"

#include <algorithm>
#include <array>
#include <windowsx.h>

namespace kiki::native::stern::detail {

void drawReleaseSearchResult(HWND window, const Context &context,
                             const DRAWITEMSTRUCT &item) {
    const auto &theme = context.brushes.theme();
    if (item.itemID >= context.choices.size() || (item.itemState & ODS_COMBOBOXEDIT) ||
        !context.choices[item.itemID].matchLength) {
        tool_chrome::drawComboItem(&item, theme);
        return;
    }

    // Keep the matched substring bold inside the shared selection background.
    const auto &choice = context.choices[item.itemID];
    const std::wstring name = displayName(*choice.release);
    const std::size_t start = std::min(choice.matchStart, name.size());
    const std::size_t length = std::min(choice.matchLength, name.size() - start);
    const std::wstring_view text(name);
    const std::array<std::wstring_view, 3> segments{
        text.substr(0, start), text.substr(start, length), text.substr(start + length)};
    ui_style::form::selection(item, L"", theme);

    const UINT dpi = dpi_scaling::forWindow(window);
    const int saved = SaveDC(item.hDC);
    IntersectClipRect(item.hDC, item.rcItem.left, item.rcItem.top,
                      item.rcItem.right, item.rcItem.bottom);
    SetBkMode(item.hDC, TRANSPARENT);
    SetTextColor(item.hDC, theme.text);
    const auto font = GetWindowFont(item.hwndItem);
    const auto bold = ui_style::createPixelFont(
        -dpi_scaling::pixels(dpi, ui_style::font::detailPixels), FW_BOLD);
    SelectObject(item.hDC, font);
    TEXTMETRICW metrics{};
    GetTextMetricsW(item.hDC, &metrics);
    int x = item.rcItem.left + dpi_scaling::pixels(dpi, ui_style::field::paddingX);
    const int y = item.rcItem.top +
        std::max<LONG>(0, (item.rcItem.bottom - item.rcItem.top - metrics.tmHeight) / 2);
    for (std::size_t i = 0; i < segments.size(); ++i) {
        if (segments[i].empty()) continue;
        SelectObject(item.hDC, i == 1 && bold ? bold : font);
        const auto count = static_cast<int>(segments[i].size());
        TextOutW(item.hDC, x, y, segments[i].data(), count);
        SIZE size{};
        GetTextExtentPoint32W(item.hDC, segments[i].data(), count, &size);
        x += size.cx;
    }
    RestoreDC(item.hDC, saved);
    if (bold) DeleteObject(bold);
}

namespace {
namespace style = ui_style::surface_style;

void checkMark(ui_style::Surface2D &s, float x, float y, COLORREF ink) {
    s.line(x - 5, y, x - 1, y + 4, ink, 2);
    s.line(x - 1, y + 4, x + 6, y - 4, ink, 2);
}

void header(ui_style::Surface2D &s, const Context &context, float width) {
    const auto &c = context.colors;
    constexpr float pad = style::margin;
    s.background(width, kBodyTop, c);
    s.box(pad, 20, 48, 48, c.group, ui_style::card::corner);
    const auto back = tool_theme::blendColor(c.accent, c.group, 35, 100);
    s.box(pad + 11, 34, 12, 9, back, 3);
    s.box(pad + 11, 37, 26, 17, back, 3);
    s.box(pad + 11, 40, 26, 14, c.accent, 3);
    if (context.review) checkMark(s, pad + 24, 47, c.well);
    else s.line(pad + 16, 45, pad + 23, 45, c.well, 2);

    const auto intro = context.review
        ? (context.romSet ? L"Kiki will verify and install one ROM set ZIP."
                          : L"Kiki will verify and install this game package.")
        : (context.offerDestination ? L"Choose an existing table folder or enter a new path."
                                    : L"Confirm the game and name its table folder.");
    s.text(pad + 62, 31, context.title(), ui_style::font::headingPixels, c.text, true);
    s.text(pad + 62, 58, intro, style::secondary, c.muted);
    if (!context.offerDestination) return;

    const float second = width - pad - 14, first = second - 56;
    s.line(first + 14, 44, second - 14, 44, context.review ? c.accent : c.line);
    s.ellipse(first - 14, 30, 28, 28, context.review ? c.group : c.accent);
    if (context.review) checkMark(s, first, 44, c.accent);
    else s.text(first, 44, L"1", ui_style::font::detailPixels, c.well, true, DWRITE_TEXT_ALIGNMENT_CENTER);
    s.ellipse(second - 14, 30, 28, 28, context.review ? c.accent : c.group);
    s.text(second, 44, L"2", ui_style::font::detailPixels, context.review ? c.well : c.muted,
           true, DWRITE_TEXT_ALIGNMENT_CENTER);
}

enum class Symbol { Folder, Archive, Files };

void pathIcon(ui_style::Surface2D &s, float cy, Symbol symbol, const style::Colors &c) {
    constexpr float x = style::margin + 26;
    if (symbol == Symbol::Folder) {
        s.box(x - 9, cy - 7, 8, 8, c.accent, 2);
        s.box(x - 9, cy - 5, 18, 12, c.accent, 2);
        s.line(x - 7, cy - 2, x + 7, cy - 2, c.well, 1.3f);
    } else if (symbol == Symbol::Archive) {
        s.box(x - 7, cy - 4, 14, 11, c.well, 2, c.accent);
        s.box(x - 9, cy - 8, 18, 5, c.accent, 1);
        s.line(x - 2, cy + 1, x + 2, cy + 1, c.accent);
    } else {
        s.box(x - 8, cy - 5, 12, 14, c.well, 2, c.accent);
        s.box(x - 4, cy - 9, 12, 14, c.well, 2, c.accent);
        s.line(x - 1, cy - 5, x + 5, cy - 5, c.accent, 1.3f);
        s.line(x - 1, cy - 1, x + 3, cy - 1, c.accent, 1.3f);
    }
}

}  // namespace

void drawLabel(const Context &context, const DRAWITEMSTRUCT &item) {
    const auto &c = context.colors;
    const auto id = item.CtlID;
    const bool hint = id == kHint || id == kReviewNote || id == kReviewChoice;
    const bool summary = id == kDetectedLabel || id == kPreviewLabel || id == kReviewTableLabel;
    const auto align = id == kHint && context.offerDestination
        ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING;
    ui_style::drawLabel(item.hDC, item.rcItem, dpi_scaling::forWindow(item.hwndItem),
        controlText(item.hwndItem), summary ? c.well : c.bottom, hint ? c.muted : c.text,
        hint ? ui_style::font::detailPixels : style::secondary, !hint, align);
}

void drawAction(const Context &context, const DRAWITEMSTRUCT &item) {
    const auto &c = context.colors;
    const bool disabled = (item.itemState & ODS_DISABLED) != 0;
    const bool primary = item.CtlID == IDOK && !disabled;
    const bool active = (item.itemState & (ODS_SELECTED | ODS_HOTLIGHT)) != 0;
    const bool utility = item.CtlID == kPathFormat;
    const auto ink = disabled ? c.muted : utility ? c.accent : primary ? c.well : c.text;
    const auto fill = style::actionFill(utility ? c.bottom : primary ? c.accent : c.button, ink, active && !disabled);
    if (!ui_style::drawAction(item, c.bottom, fill, primary || utility ? fill : c.line, ink, primary))
        tool_chrome::drawStandardButton(&item, context.brushes.theme(), {0, 0, 0, IDOK});
}

void paintWindow(HWND window, const Context &context, HDC dc, const RECT &client) {
    const auto dpi = dpi_scaling::forWindow(window);
    const auto &c = context.colors;
    if (ui_style::drawControl(dc, client, dpi, c.bottom, [&](auto &s, float w, float) {
        constexpr float pad = style::margin;
        header(s, context, w);
        if (context.review) {
            constexpr float row = kReviewRowHeight;
            constexpr float divider = kBodyTop + row;
            s.box(pad, kBodyTop, w - 2 * pad, 2 * row, c.well, ui_style::card::corner, c.line);
            pathIcon(s, kBodyTop + row / 2.f, Symbol::Folder, c);
            s.line(kPathInset, divider, w - pad - ui_style::card::padding, divider, c.line, 1);
            pathIcon(s, divider + row / 2.f, context.romSet ? Symbol::Archive : Symbol::Files, c);
            s.ellipse(pad + 1, 339, 16, 16, c.muted, 1.4f);
            s.text(pad + 9, 347, L"i", style::label, c.muted, true, DWRITE_TEXT_ALIGNMENT_CENTER);
        } else {
            const int top = context.offerDestination ? kPreviewTop : kBodyTop;
            const int height = context.offerDestination ? 90 : kRowHeight;
            s.box(pad, top, w - 2 * pad, height, c.well, ui_style::card::corner, c.line);
            pathIcon(s, top + height / 2.f, context.offerDestination && !context.romSet
                     ? Symbol::Files : Symbol::Archive, c);
        }
    })) return;
    FillRect(dc, &client, context.brushes.background());
    tool_chrome::paintHeader(window, dc, client, context.brushes.theme(), context.title(), 0);
}

}  // namespace kiki::native::stern::detail
