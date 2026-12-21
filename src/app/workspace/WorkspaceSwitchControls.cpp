#include "WorkspaceWindowOperations.h"

namespace kiki::native::workspace {

void createSwitchControls(Context *context) {
    HWND window = context->window;
        addChild(context, L"EDIT", L"C9", ES_AUTOHSCROLL | WS_TABSTOP,
                 IdSwitch);
        addChild(context, L"BUTTON", L"Tap", BS_PUSHBUTTON, IdTap);
        addChild(context, L"BUTTON", L"Hold", BS_PUSHBUTTON, IdClose);
        addChild(context, L"BUTTON", L"Release", BS_PUSHBUTTON, IdOpen);
        for (const auto &[id, label] :
             std::array<std::pair<int, const wchar_t *>, 9>{{
                 {IdBack, L"\u21a9  BACK"}, {IdMinus, L"\u2212"},
                 {IdPlus, L"+"}, {IdService, L"SELECT"},
                 {IdLeft, L"\u25c0  LEFT"},
                 {IdAction, L"ACTION"},
                 {IdRight, L"RIGHT  \u25b6"},
                 {IdCoin, L"\u25cf  COIN"},
                 {IdStart, L"START"}}})
            addChild(context, L"BUTTON", label, BS_PUSHBUTTON, id);
        addChild(context, L"BUTTON", L"History: Off", BS_PUSHBUTTON, IdSwitchHistory);
        addChild(context, L"BUTTON", L"Layout view", BS_PUSHBUTTON,
                 IdSwitchView);
        addChild(context, L"BUTTON", L"Playfield", BS_PUSHBUTTON,
                 IdSwitchPlayfield);
        addChild(context, L"BUTTON", L"Control switches",
                 BS_PUSHBUTTON, IdOwnership);
        addChild(context, L"BUTTON", L"All tools", BS_PUSHBUTTON,
                 IdToolPalette);
        addChild(context, L"BUTTON", L"Release all", BS_PUSHBUTTON,
                 IdReleaseAll);
        addChild(context, L"BUTTON", L"Bind key...", BS_PUSHBUTTON, IdSwitchBinding);
        addChild(context, L"STATIC", L"Attach to VPX or start a ROM test",
                 SS_LEFT | SS_CENTERIMAGE, IdSwitchStatus);
        HWND list = addChild(
            context, WC_LISTVIEWW, L"",
            LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS |
                WS_TABSTOP,
            IdSwitchList);
        ListView_SetExtendedListViewStyle(
            list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER |
                      LVS_EX_GRIDLINES);
        refreshThemeBrushes(context);
        for (const auto &[heading, width] :
             std::array<std::pair<const wchar_t *, int>, 5>{{
                 {L"ID", 80}, {L"ADDRESS", 110}, {L"SWITCH", 340},
                 {L"REQUEST", 90}, {L"VISIBLE", 90}}}) {
            LVCOLUMNW column{};
            column.mask = LVCF_TEXT | LVCF_WIDTH;
            column.pszText = const_cast<wchar_t *>(heading);
            column.cx = scaled(window, width);
            ListView_InsertColumn(list,
                                  Header_GetItemCount(
                                      ListView_GetHeader(list)),
                                  &column);
        }
        HWND grid = CreateWindowExW(
            0, kSwitchGridClassName, L"",
            WS_CHILD | WS_TABSTOP, 0, 0, 10, 10, context->window,
            reinterpret_cast<HMENU>(
                static_cast<INT_PTR>(IdSwitchGrid)),
            context->owner->instance, context);
        if (grid)
            tool_chrome::applyControlFont(grid);
        refreshSwitchMatrix(context);
        setSwitchView(context,
            context->owner->settings &&
            context->owner->settings->switchView == L"layout", false);
        loadPlayfield(context);
}

}  // namespace kiki::native::workspace
