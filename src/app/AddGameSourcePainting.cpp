#include "LaunchpadStyle.h"
#include "AddGameSourceChoices.h"
#include "platform/windows/style/FeaturedAction.h"
#include "platform/windows/style/FormSurface.h"
#include "modules/workspace/shell/ToolWindowChrome.h"

namespace kiki::gadget_app {
namespace style = native::ui_style;

void drawAddGameSourceButton(const DRAWITEMSTRUCT *item, const AddGameSourceContext *context) {
    const auto *state = context ? context->state : nullptr;
    const auto colors = launchpadColors(state);
    const auto dpi = GetDpiForWindow(item->hwndItem);
    const bool pressed = (item->itemState & ODS_SELECTED) != 0;
    const bool primary = item->CtlID == add_game_sources::primary;
    if (item->CtlID == IDCANCEL) {
        auto header = native::tool_theme::forPalette(state ? state->workbench.launchpadPalette : L"purple");
        header.background = colors.bottom;
        native::tool_chrome::drawButton(item, header, native::tool_theme::closeButton(pressed),
                                       native::tool_chrome::Glyph::Close, false);
        return;
    }
    const auto face = primary ? native::tool_theme::featuredActionButton(
        state ? state->workbench.launchpadPalette : L"purple", pressed, highContrastEnabled())
        : native::tool_theme::ButtonColors{pressed ? colors.selected : colors.group, colors.line, colors.text};
    const auto *button = add_game_sources::findButton(item->CtlID);
    if (!button) return;
    const style::form::ChoiceIcon icon{button->mark, colors, false, true};
    const std::wstring_view caption(button->text);
    const auto split = caption.find(L'\n');
    const auto title = caption.substr(0, split);
    const auto detail = split == caption.npos ? std::wstring_view{} : caption.substr(split+1);
    if (style::form::choice(*item, dpi, title, detail, colors.bottom, face.fill, face.edge,
                            face.text, primary ? face.text : colors.muted, false, &icon)) return;

    const int saved = SaveDC(item->hDC);
    style::fillSurface(item->hDC, item->rcItem, face.fill, face.edge,
                       dpiPixels(dpi, 2*style::surface_style::actionCorner));
    SetBkMode(item->hDC, TRANSPARENT);
    SetTextColor(item->hDC, face.text);
    if (context && context->font) SelectObject(item->hDC, context->font);
    RECT bounds = item->rcItem;
    InflateRect(&bounds, -dpiPixels(dpi, 14), -dpiPixels(dpi, 10));
    const UINT align = detail.empty() ? DT_SINGLELINE | DT_VCENTER : 0;
    DrawTextW(item->hDC, button->text, -1, &bounds, DT_LEFT | DT_END_ELLIPSIS | DT_NOPREFIX | align);
    if (native::owner_draw_button::focusVisible(*item)) DrawFocusRect(item->hDC, &bounds);
    RestoreDC(item->hDC, saved);
}

void paintAddGameSourceWindow(HWND window, const AddGameSourceContext *context) {
    const auto colors = launchpadColors(context ? context->state : nullptr);
    const auto dpi = GetDpiForWindow(window);
    native::tool_chrome::paintBuffered(window, [&](HDC dc, const RECT &client) {
        using namespace add_game_sources;
        constexpr struct { const wchar_t *text; int y; } headings[] = {
            {L"Games and updates", gamesTop - 22}, {L"VPX tables", tablesTop - 22}
        };
        if (style::drawControl(dc, client, dpi, colors.bottom, [&](auto &s, float w, float) {
            s.text(margin, 36, L"Add a game", style::surface_style::title, colors.text, true);
            s.line(margin, 70, w-margin, 70, colors.line, 1);
            for (const auto &heading : headings)
                s.text(margin, heading.y, heading.text, style::surface_style::secondary, colors.muted, true);
        })) return;
        SetDCBrushColor(dc, colors.bottom);
        FillRect(dc, &client, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        SetTextColor(dc, colors.text);
        SetBkMode(dc, TRANSPARENT);
        const auto label = [&](const wchar_t *text, int y) {
            RECT bounds{dpiPixels(dpi, margin), dpiPixels(dpi, y - 16),
                        client.right - dpiPixels(dpi, margin), dpiPixels(dpi, y + 16)};
            DrawTextW(dc, text, -1, &bounds, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
        };
        label(L"Add a game", 36);
        for (const auto &heading : headings) label(heading.text, heading.y);
    });
}
}  // namespace kiki::gadget_app
