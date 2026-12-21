#include "WorkspaceWindowOperations.h"

#include <array>
#include <utility>

namespace kiki::native::workspace {

void createDeviceControls(Context *context) {
    HWND window = context->window;
        context->deviceActivitySession.clear();
        addChild(context, L"BUTTON", L"All", BS_PUSHBUTTON,
                 IdDeviceAll);
        for (const auto &[table, id] :
             std::array<std::pair<manual_reference::Table, int>, 4>{{
                 {manual_reference::Table::Driver, IdDeviceDrivers},
                 {manual_reference::Table::Switch, IdDeviceSwitches},
                 {manual_reference::Table::Light, IdDeviceLights},
                 {manual_reference::Table::Motor, IdDeviceMotors}}})
            addChild(context, L"BUTTON",
                     std::wstring(manual_reference::title(table)).c_str(),
                     BS_PUSHBUTTON, id);
        addChild(context, L"BUTTON", L"Reset activity", BS_PUSHBUTTON,
                 IdDeviceResetActivity);
        addChild(context, L"STATIC", L"", SS_LEFT, IdDeviceActivityStatus);
        HWND list = addChild(context, WC_LISTVIEWW, L"",
            LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS,
            IdDeviceList);
        ListView_SetExtendedListViewStyle(
            list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER |
                      LVS_EX_GRIDLINES);
        refreshThemeBrushes(context);
        for (const auto &[heading, width] :
             std::array<std::pair<const wchar_t *, int>, 11>{{
                 // The manual's own column names where it has them: ID,
                 // Name and Address; Type is its Type column.
                 {L"ID", 85}, {L"ADDRESS", 115}, {L"SLOT", 60},
                 {L"INDEX", 65}, {L"TYPE", 100}, {L"STATE", 105},
                 {L"NAME", 250}, {L"ACTIVATIONS", 110}, {L"LAST FIRED", 125},
                 {L"DURATION", 100}, {L"POWER", 95}}}) {
            LVCOLUMNW column{};
            column.mask = LVCF_TEXT | LVCF_WIDTH;
            column.pszText = const_cast<wchar_t *>(heading);
            column.cx = scaled(window, width);
            ListView_InsertColumn(
                list, Header_GetItemCount(ListView_GetHeader(list)),
                &column);
        }
        const remote::Snapshot attached = context->owner->remoteSession
            ? context->owner->remoteSession->snapshot()
            : remote::Snapshot{};
        const remote::Snapshot snapshot =
            liveDeviceSnapshot(context, attached);
        populateDeviceList(context, snapshot);
}

void createChartControls(Context *context) {
    HWND window = context->window;
        addChild(context, WC_COMBOBOXW, L"",
                 CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
                 IdChartDevice);
        addChild(context, L"EDIT", L"250",
                 ES_NUMBER | ES_CENTER | WS_BORDER | WS_TABSTOP,
                 IdChartThreshold);
        addChild(context, L"EDIT", L"1200",
                 ES_NUMBER | ES_CENTER | WS_BORDER | WS_TABSTOP,
                 IdChartDwellOn);
        addChild(context, L"EDIT", L"1500",
                 ES_NUMBER | ES_CENTER | WS_BORDER | WS_TABSTOP,
                 IdChartDwellOff);
        addChild(context, L"EDIT", L"60",
                 ES_NUMBER | ES_CENTER | WS_BORDER | WS_TABSTOP,
                 IdChartWindow);
        for (int id : {IdChartThreshold, IdChartDwellOn,
                       IdChartDwellOff, IdChartWindow})
            SendMessageW(GetDlgItem(window, id), EM_SETLIMITTEXT, 4, 0);
        refreshChartControlState(context);
}

}  // namespace kiki::native::workspace
