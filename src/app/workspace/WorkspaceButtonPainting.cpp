#include "WorkspaceWindowOperations.h"
#include "WorkspacePalettePainting.h"
#include "platform/windows/style/SpecialtyColors.h"

namespace ui_style = kiki::native::ui_style;

namespace kiki::native::workspace {

void drawWorkspaceButton(const DRAWITEMSTRUCT *item) {
    const bool pressed = (item->itemState & ODS_SELECTED) != 0;
    const bool disabled = (item->itemState & ODS_DISABLED) != 0;
    const auto *context = reinterpret_cast<const Context *>(
        GetWindowLongPtrW(GetParent(item->hwndItem), GWLP_USERDATA));
    const ToolTheme theme = toolTheme(context);
    const int id = static_cast<int>(item->CtlID);
    if (context && context->kind == Kind::Palette) {
        const auto *settings = context->owner->settings;
        if (toolkit::draw(*item, theme, !settings || settings->autoOpenToolkit,
                          context->paletteCollapsed, context->owner->isPinned(context))) return;
        if (item->CtlType == ODT_STATIC) {
            wchar_t label[512]{};
            GetWindowTextW(item->hwndItem, label, 512);
            ui_style::drawLabel(item->hDC, item->rcItem, GetDpiForWindow(item->hwndItem),
                                label, theme.background, theme.text, 14);
            return;
        }
    }
    const bool deviceToggle = id >= IdDeviceAll && id <= IdDeviceMotors;
    const bool deviceSelected = deviceToggle && context &&
        context->deviceView == id - IdDeviceAll;
    const bool fpsSelected = id == IdPaletteFps && context &&
        context->owner->settings && context->owner->settings->showFps;
    const bool startButton = id == IdStart;
    const bool windowPinned = tool_chrome::pinned(GetParent(item->hwndItem));

    tool_theme::ButtonColors colors = tool_theme::standardButton(theme, pressed);
    tool_chrome::Glyph glyph = tool_chrome::Glyph::Label;
    if (id == IdWindowPin) glyph = tool_chrome::Glyph::Pin;
    else if (id == IdWindowClose) glyph = tool_chrome::Glyph::Close;
    if (id == IdSwitchView) {
        colors.fill = pressed ? theme.buttonPressed : theme.panel;
        colors.edge = theme.accent;
    }
    if (disabled) {
        colors = tool_theme::disabledButton();
    } else if (id == IdWindowClose) {
        colors = tool_theme::closeButton(pressed);
    } else if (id == IdWindowPin) {
        colors = tool_theme::pinButton(windowPinned, pressed);
    } else if (deviceSelected || fpsSelected) {
        colors = tool_theme::selectedButton(theme);
    } else if (id == IdBack || startButton) {
        colors = {pressed ? ui_style::device::startPressed : ui_style::device::start,
                  ui_style::device::startEdge, ui_style::color::text};
    } else if (id == IdService) {
        colors = {pressed ? ui_style::device::servicePressed : ui_style::device::service,
                  ui_style::device::serviceEdge, ui_style::device::serviceText};
    } else if (id == IdMinus || id == IdPlus) {
        colors.fill = pressed ? ui_style::device::adjustPressed : ui_style::device::adjust;
        colors.edge = ui_style::device::adjustEdge;
    } else if (id == IdLeft || id == IdRight) {
        colors.fill = pressed ? ui_style::device::navigatePressed : ui_style::device::navigate;
        colors.edge = ui_style::device::navigateEdge;
    } else if (id == IdCoin) {
        colors.fill = pressed ? ui_style::device::coinPressed : ui_style::device::coin;
        colors.edge = ui_style::device::coinEdge;
    }
    tool_chrome::drawButton(item, theme, colors, glyph, windowPinned,
                            startButton);
}

}  // namespace kiki::native::workspace
