#include "WorkspaceWindowOperations.h"
#include "WorkspacePaletteRouting.h"
#include "platform/windows/style/ControlSurface.h"

namespace kiki::native::workspace {

void paintToolChrome(Context *context, HDC device, const RECT &client) {
    if (context->kind == Kind::Palette) {
        const auto theme = toolTheme(context);
        const auto colors = ui_style::surface_style::colors(theme);
        if (ui_style::drawControl(device, client, GetDpiForWindow(context->window), theme.background,
                [&](auto &s, float width, float height) {
                    const bool mini = context->paletteCollapsed;
                    const auto m = toolkit_layout::metrics(mini);
                    if (!mini) {
                        for (float x : {12.f, 17.f})
                            for (float y : {16.f, 21.f, 26.f})
                                s.ellipse(x-1, y-1, 2, 2, colors.muted);
                    }
                    s.text(mini ? 12 : 30, 21, L"Toolkit", mini ? 16 : 19, colors.text, true);
                    s.line(0, toolkit_layout::kHeader - .5f, width, toolkit_layout::kHeader - .5f,
                           colors.line, 1);
                    s.box(m.margin, m.top, width - 2*m.margin, height - m.top - m.footer, colors.line);
                    // An incomplete row can appear while a game publishes optional tools.
                    int count = 0;
                    for (const auto &tool : kPaletteTools)
                        if (GetWindowLongPtrW(GetDlgItem(context->window, tool.id), GWL_STYLE) & WS_VISIBLE)
                            ++count;
                    if (count % toolkit_layout::kColumns) {
                        const auto empty = toolkit_layout::cell(m, static_cast<int>(width + .5f),
                                                               static_cast<int>(height + .5f), count, count);
                        s.box(empty.x, empty.y, width - m.margin - empty.x - 1, empty.height, theme.background);
                    }
                })) return;
    }
    /* Keep the title clear of the header controls each tool places to the
     * left of the pin and close icons. */
    const int titleRightInset = usesPlayfieldView(context->kind) ? 338 :
                                context->kind == Kind::Devices ? 410 :
                                context->kind == Kind::Palette ? 210 : 108;
    const auto title = context->kind == Kind::Palette ? std::wstring(windowTitle(context->kind)) :
        workspace_title::taskbarTitle(windowRole(context->kind), context->owner->gameTitle);
    tool_chrome::paintHeader(context->window, device, client,
                             toolTheme(context), title.c_str(),
                             titleRightInset);
}

void paintSwitchToolWell(Context *context, HDC device, const RECT &client) {
    const ToolTheme theme = toolTheme(context);
    const int margin = scaled(context->window, 10);
    RECT well{margin, toolHeaderHeight(context->window) +
                          scaled(context->window, 150),
              client.right - margin, client.bottom - margin};
    ui_style::toolPanel(context->window, device, well, theme, theme.panel);
}

}  // namespace kiki::native::workspace
