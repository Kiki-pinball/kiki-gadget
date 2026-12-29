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
    wchar_t value[256]{};
    GetWindowTextW(item->hwndItem, value, static_cast<int>(std::size(value)));
    const std::wstring_view caption(value);
    const auto split = caption.find(L'\n');
    const auto title = caption.substr(0, split);
    const auto detail = split == caption.npos ? std::wstring_view{} : caption.substr(split+1);
    if (style::form::choice(*item, dpi, title, detail, colors.bottom, face.fill, face.edge,
                            face.text, primary ? face.text : colors.muted)) return;

    const int saved = SaveDC(item->hDC);
    style::fillSurface(item->hDC, item->rcItem, face.fill, face.edge,
                       dpiPixels(dpi, 2*style::surface_style::actionCorner));
    SetBkMode(item->hDC, TRANSPARENT);
    SetTextColor(item->hDC, face.text);
    if (context && context->font) SelectObject(item->hDC, context->font);
    RECT bounds = item->rcItem;
    InflateRect(&bounds, -dpiPixels(dpi, 14), -dpiPixels(dpi, 10));
    DrawTextW(item->hDC, value, -1, &bounds, DT_LEFT | DT_END_ELLIPSIS | DT_NOPREFIX);
    if (native::owner_draw_button::focusVisible(*item)) DrawFocusRect(item->hDC, &bounds);
    RestoreDC(item->hDC, saved);
}

void paintAddGameSourceWindow(HWND window, const AddGameSourceContext *context) {
    const auto colors = launchpadColors(context ? context->state : nullptr);
    const auto dpi = GetDpiForWindow(window);
    native::tool_chrome::paintBuffered(window, [&](HDC dc, const RECT &client) {
        constexpr auto hint = L"Start a download, install a file or use games already on this computer.";
        if (style::drawControl(dc, client, dpi, colors.bottom, [&](auto &s, float w, float) {
            constexpr int pad = add_game_sources::margin;
            s.text(pad, 36, L"Add a game", style::surface_style::title, colors.text, true);
            s.line(pad, 70, w-pad, 70, colors.line, 1);
            s.text(pad, 94, L"Choose a source", style::surface_style::item, colors.text, true);
            s.text(pad, 119, hint, style::surface_style::secondary, colors.muted, false,
                   DWRITE_TEXT_ALIGNMENT_LEADING, w-2*pad);
        })) return;
        SetDCBrushColor(dc, colors.bottom);
        FillRect(dc, &client, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        SetTextColor(dc, colors.text);
        SetBkMode(dc, TRANSPARENT);
        RECT title = client;
        InflateRect(&title, -dpiPixels(dpi, 24), -dpiPixels(dpi, 24));
        DrawTextW(dc, L"Add a game\n\nChoose a source", -1, &title, DT_LEFT | DT_NOPREFIX);
    });
}
}  // namespace kiki::gadget_app
