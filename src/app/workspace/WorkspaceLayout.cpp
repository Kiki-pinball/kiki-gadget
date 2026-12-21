#include "WorkspaceWindowOperations.h"
#include "platform/windows/style/SurfaceStyle.h"
#include "WorkspacePaletteRouting.h"

namespace ui_style = kiki::native::ui_style;

namespace kiki::native::workspace {

void layout(Context *context) {
    RECT client{};
    GetClientRect(context->window, &client);
    if (context->kind == Kind::Rom) {
        layoutRomControls(context, client);
        return;
    }
    const int margin = scaled(context->window, ui_style::window::margin);
    const int gap = scaled(context->window, ui_style::window::gap);
    const int buttonHeight = scaled(context->window, ui_style::surface_style::tool::actionHeight);
    const int header = usesNativeFrame(context->kind) ? 0 :
                       toolHeaderHeight(context->window);
    if (!usesNativeFrame(context->kind) && context->kind != Kind::Palette) {
        const int icon = scaled(context->window, tool_chrome::kHeaderIconSize);
        tool_chrome::layoutHeaderIcons(context->window, client, IdWindowPin,
                                       IdWindowClose);
        if (usesPlayfieldView(context->kind)) {
            int x = std::max(margin, static_cast<int>(client.right) - margin -
                                         icon * 2 - gap -
                                         scaled(context->window, 212));
            for (const auto &[id, width] :
                 std::array<std::pair<int, int>, 2>{{
                     {IdPlayfieldLayoutEditor, 130}, {IdPlayfieldReload, 66}}}) {
                MoveWindow(GetDlgItem(context->window, id), x,
                           scaled(context->window, 10),
                           scaled(context->window, width), icon, TRUE);
                x += scaled(context->window, width) + gap;
            }
        } else if (context->kind == Kind::Devices) {
            const std::array<std::pair<int, int>, 5> tabs{{
                {IdDeviceAll, 48}, {IdDeviceDrivers, 122},
                {IdDeviceSwitches, 124}, {IdDeviceLights, 114},
                {IdDeviceMotors, 118}}};
            int tabsWidth = gap * static_cast<int>(tabs.size() - 1);
            for (const auto &[id, width] : tabs)
                tabsWidth += scaled(context->window, width);
            int x = std::max(margin, static_cast<int>(client.right) - margin -
                                         icon * 2 - gap - tabsWidth);
            for (const auto &[id, width] : tabs) {
                MoveWindow(GetDlgItem(context->window, id), x,
                           scaled(context->window, 10),
                           scaled(context->window, width), icon, TRUE);
                x += scaled(context->window, width) + gap;
            }
        }
    }
    if (context->kind == Kind::Palette) {
        using namespace toolkit_layout;
        const HWND window = context->window;
        const int dpi = GetDpiForWindow(window);
        const int w = MulDiv(client.right, 96, dpi);
        const int h = MulDiv(client.bottom, 96, dpi);
        const auto visible = [window](int id) {
            return (GetWindowLongPtrW(GetDlgItem(window, id), GWL_STYLE) & WS_VISIBLE) != 0;
        };
        const auto place = [window](int id, int x, int y, int width, int height) {
            MoveWindow(GetDlgItem(window, id), scaled(window, x), scaled(window, y),
                       scaled(window, x+width) - scaled(window, x),
                       scaled(window, y+height) - scaled(window, y), TRUE);
        };
        const bool mini = context->paletteCollapsed;
        const auto m = metrics(mini);
        int right = w - 9;
        for (int id : {IdWindowClose, IdPaletteCollapse, IdWindowPin}) {
            place(id, right - 28, 7, 28, 28);
            right -= 32;
        }
        if (!mini) {
            if (visible(IdPaletteFps)) {
                place(IdPaletteFps, right - 72, 7, 72, 28);
                right -= 78;
            }
            place(IdPaletteClock, 106, 7, right - 112, 28);
            place(IdPaletteGame, 16, 48, w - 100, 35);
            place(IdPaletteChooseGame, w - 75, 52, 28, 28);
            place(IdPaletteAutoOpen, w - 41, 52, 28, 28);
        }
        int count = 0;
        for (const auto &tool : kPaletteTools) if (visible(tool.id)) ++count;
        int index = 0;
        for (const auto &tool : kPaletteTools) {
            if (!visible(tool.id)) continue;
            const auto c = cell(m, w, h, count, index++);
            place(tool.id, c.x, c.y, c.width, c.height);
        }
        const int action = mini ? 28 : 36;
        const int launch = mini ? action : 140;
        const int y = h - (mini ? 42 : 53);
        right = w - (mini ? 9 : 13) - launch;
        place(IdPaletteLaunchVpx, right, y, launch, action);
        for (int id : {IdPaletteStop, IdPalettePause}) {
            if (!visible(id)) continue;
            right -= action + (mini ? 4 : 7);
            place(id, right, y, action, action);
        }
        const int inset = mini ? 10 : 17;
        place(IdPaletteGameStatus, inset, y, std::max(1, right - inset - 5), action);
        return;
    }
    if (context->kind == Kind::Switches) {
        const int controlsTop = header + margin;
        MoveWindow(GetDlgItem(context->window, IdSwitch), margin, controlsTop,
                   scaled(context->window, 100), buttonHeight, TRUE);
        const std::array<int, 3> actions{IdTap, IdClose, IdOpen};
        int x = margin + scaled(context->window, 108);
        for (int id : actions) {
            MoveWindow(GetDlgItem(context->window, id), x, controlsTop,
                       scaled(context->window, 76), buttonHeight, TRUE);
            x += scaled(context->window, 84);
        }
        MoveWindow(GetDlgItem(context->window, IdSwitchView), x, controlsTop,
                   scaled(context->window, 120), buttonHeight, TRUE);
        x += scaled(context->window, 128);
        MoveWindow(GetDlgItem(context->window, IdSwitchPlayfield), x,
                   controlsTop, scaled(context->window, 112), buttonHeight,
                   TRUE);
        x += scaled(context->window, 120);
        MoveWindow(GetDlgItem(context->window, IdSwitchHistory), x,
                   controlsTop, scaled(context->window, 108), buttonHeight, TRUE);
        const std::array<std::pair<int, int>, 9> quick{{
            {IdBack, 76}, {IdMinus, 46}, {IdPlus, 46}, {IdService, 76},
            {IdLeft, 80}, {IdAction, 76}, {IdRight, 80}, {IdCoin, 68}, {IdStart, 68}}};
        const int quickWidth = scaled(context->window, 616) + gap * 8;
        x = std::max(margin,
                     (static_cast<int>(client.right) - quickWidth) / 2);
        const int y = controlsTop + buttonHeight + gap;
        for (const auto &[id, logicalWidth] : quick) {
            const int width = scaled(context->window, logicalWidth);
            MoveWindow(GetDlgItem(context->window, id), x, y, width,
                       buttonHeight, TRUE);
            x += width + gap;
        }
        MoveWindow(GetDlgItem(context->window, IdOwnership), margin,
                   y + buttonHeight + gap, scaled(context->window, 172),
                   buttonHeight, TRUE);
        MoveWindow(GetDlgItem(context->window, IdReleaseAll),
                   margin + scaled(context->window, 180),
                   y + buttonHeight + gap, scaled(context->window, 112),
                   buttonHeight, TRUE);
        MoveWindow(GetDlgItem(context->window, IdToolPalette),
                   margin + scaled(context->window, 300),
                   y + buttonHeight + gap, scaled(context->window, 104),
                   buttonHeight, TRUE);
        MoveWindow(GetDlgItem(context->window, IdSwitchStatus),
                   margin + scaled(context->window, 536),
                   y + buttonHeight + gap,
                   std::max<LONG>(1, client.right - margin * 2 -
                                        scaled(context->window, 536)),
                   buttonHeight, TRUE);
        MoveWindow(GetDlgItem(context->window, IdSwitchBinding),
                   margin + scaled(context->window, 416), y + buttonHeight + gap,
                   scaled(context->window, 112), buttonHeight, TRUE);
        const int contentTop = y + buttonHeight * 2 + gap * 2;
        const int contentHeight = std::max<LONG>(
            1, client.bottom - (y + buttonHeight * 2 + gap * 3));
        for (int id : {IdSwitchList, IdSwitchGrid})
            MoveWindow(GetDlgItem(context->window, id), margin, contentTop,
                       client.right - margin * 2, contentHeight, TRUE);
        roundChildWindow(GetDlgItem(context->window, IdSwitchList), ui_style::field::corner);
        roundChildWindow(GetDlgItem(context->window, IdSwitchGrid), ui_style::field::corner);
    } else if (context->kind == Kind::Lights ||
               context->kind == Kind::Topper ||
               context->kind == Kind::Expression ||
               context->kind == Kind::Mechanisms) {
        if (context->kind == Kind::Topper) {
            const int optionTop = header + margin;
            MoveWindow(GetDlgItem(context->window, IdTopperEnabled), margin,
                       optionTop, client.right - margin * 2,
                       scaled(context->window, 28), TRUE);
            MoveWindow(GetDlgItem(context->window, IdTopperOverrideWarning),
                       margin, optionTop + scaled(context->window, 28),
                       client.right - margin * 2,
                       scaled(context->window, 48), TRUE);
        }
        const int sliderTop = std::max(
            header + margin,
            static_cast<int>(client.bottom) - margin -
                scaled(context->window, 32));
        MoveWindow(GetDlgItem(context->window, IdPlayfieldBloom),
                   margin + scaled(context->window, 94), sliderTop,
                   std::max(1L, client.right - margin * 2 -
                                   scaled(context->window, 94)),
                   scaled(context->window, 28), TRUE);
    } else if (context->kind == Kind::Devices) {
        const int infoTop = header + scaled(context->window, 10);
        const int resetWidth = scaled(context->window, 155);
        MoveWindow(GetDlgItem(context->window, IdDeviceResetActivity), margin,
                   infoTop, resetWidth, buttonHeight, TRUE);
        MoveWindow(GetDlgItem(context->window, IdDeviceActivityStatus),
                   margin + resetWidth + gap, infoTop,
                   std::max(1L, client.right - margin * 2 - resetWidth - gap),
                   scaled(context->window, 66), TRUE);
        const int top = infoTop + scaled(context->window, 76);
        MoveWindow(GetDlgItem(context->window, IdDeviceList), margin,
                   top, client.right - margin * 2,
                   std::max(1L, client.bottom - top - margin),
                   TRUE);
        roundChildWindow(GetDlgItem(context->window, IdDeviceList), ui_style::field::corner);
    } else if (context->kind == Kind::Charts) {
        const int top = header + scaled(context->window, 10);
        MoveWindow(GetDlgItem(context->window, IdChartDevice), margin, top,
                   std::max(1L, client.right - margin * 2), buttonHeight, TRUE);
        const int controlTop = top + buttonHeight + gap +
                               scaled(context->window, 18);
        const int groupWidth = std::max(1, static_cast<int>(
            (client.right - margin * 2 - gap * 3) / 4));
        const std::array<int, 4> controls{
            IdChartThreshold, IdChartDwellOn, IdChartDwellOff, IdChartWindow};
        for (size_t index = 0; index < controls.size(); ++index) {
            const int groupLeft = margin + static_cast<int>(index) *
                                           (groupWidth + gap);
            MoveWindow(GetDlgItem(context->window, controls[index]),
                       groupLeft, controlTop, groupWidth, buttonHeight, TRUE);
        }
    } else if (context->kind == Kind::Playtests) {
        const int descriptionTop = header + margin;
        const int descriptionHeight = scaled(context->window, 110);
        MoveWindow(GetDlgItem(context->window, IdPlaytestDescription), margin,
                   descriptionTop, client.right - margin * 2, descriptionHeight, TRUE);
        const int top = descriptionTop + descriptionHeight + gap;
        const int fieldHeight = scaled(context->window, 38);
        const int labelWidth = scaled(context->window, 72);
        const int scopeLabelWidth = scaled(context->window, 42);
        const int scopeWidth = scaled(context->window, 118);
        MoveWindow(GetDlgItem(context->window, IdPlaytestScopeLabel), margin,
                   top, scopeLabelWidth, fieldHeight, TRUE);
        MoveWindow(GetDlgItem(context->window, IdPlaytestScope),
                   margin + scopeLabelWidth, top, scopeWidth, fieldHeight, TRUE);
        const int scenarioLeft = margin + scopeLabelWidth + scopeWidth + gap;
        MoveWindow(GetDlgItem(context->window, IdPlaytestScenarioLabel), scenarioLeft,
                   top, labelWidth, fieldHeight, TRUE);
        MoveWindow(GetDlgItem(context->window, IdPlaytestScenario),
                   scenarioLeft + labelWidth, top,
                   client.right - margin - scenarioLeft - labelWidth, fieldHeight, TRUE);
        const int actionTop = top + fieldHeight + gap;
        const int toolWidth = scaled(context->window, 140);
        const int toolsLeft = client.right - margin - toolWidth * 2 - gap;
        MoveWindow(GetDlgItem(context->window, IdPlaytestActionLabel), margin,
                   actionTop, labelWidth, fieldHeight, TRUE);
        MoveWindow(GetDlgItem(context->window, IdPlaytestAction),
                   margin + labelWidth, actionTop,
                   toolsLeft - gap - margin - labelWidth, fieldHeight, TRUE);
        MoveWindow(GetDlgItem(context->window, IdPlaytestSwitches), toolsLeft,
                   actionTop, toolWidth, buttonHeight, TRUE);
        MoveWindow(GetDlgItem(context->window, IdPlaytestDevices),
                   toolsLeft + toolWidth + gap, actionTop, toolWidth, buttonHeight, TRUE);
        const int actionsTop = top + (fieldHeight + gap) * 2;
        const std::array<std::pair<int, int>, 6> actions{{
            {IdPlaytestRun, 74}, {IdPlaytestRestartRun, 118},
            {IdPlaytestStop, 74}, {IdPlaytestReload, 76},
            {IdPlaytestNew, 108}, {IdPlaytestFolder, 104}}};
        int x = margin;
        for (const auto &[id, width] : actions) {
            MoveWindow(GetDlgItem(context->window, id), x, actionsTop,
                       scaled(context->window, width), buttonHeight, TRUE);
            x += scaled(context->window, width) + gap;
        }
        const int checkpointTop = actionsTop + buttonHeight + gap;
        MoveWindow(GetDlgItem(context->window, IdCheckpointName), margin,
                   checkpointTop, scaled(context->window, 170), fieldHeight,
                   TRUE);
        MoveWindow(GetDlgItem(context->window, IdCheckpointSave),
                   margin + scaled(context->window, 180), checkpointTop,
                   scaled(context->window, 92), buttonHeight, TRUE);
        MoveWindow(GetDlgItem(context->window, IdCheckpointList),
                   margin + scaled(context->window, 282), checkpointTop,
                   std::max(1L, client.right - margin * 2 -
                                      scaled(context->window, 552)),
                   fieldHeight, TRUE);
        MoveWindow(GetDlgItem(context->window, IdCheckpointRestore),
                   client.right - margin - scaled(context->window, 260),
                   checkpointTop, scaled(context->window, 120), buttonHeight,
                   TRUE);
        MoveWindow(GetDlgItem(context->window, IdCheckpointDrop),
                   client.right - margin - scaled(context->window, 130),
                   checkpointTop, scaled(context->window, 130), buttonHeight,
                   TRUE);
        const int resultsTop = checkpointTop + fieldHeight + gap;
        const int resultsLabelHeight = scaled(context->window, 24);
        MoveWindow(GetDlgItem(context->window, IdPlaytestResultsLabel), margin,
                   resultsTop, client.right - margin * 2, resultsLabelHeight, TRUE);
        const int detailTop = resultsTop + resultsLabelHeight;
        MoveWindow(GetDlgItem(context->window, IdPlaytestDetail), margin,
                   detailTop, client.right - margin * 2,
                   std::max(1L, client.bottom - detailTop - margin), TRUE);
        roundChildWindow(GetDlgItem(context->window, IdPlaytestDetail), ui_style::field::corner);
    }
}

}  // namespace kiki::native::workspace
