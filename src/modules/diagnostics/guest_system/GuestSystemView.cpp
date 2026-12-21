#include "platform/windows/style/SurfaceStyle.h"
#include "GuestSystemWindowDetail.h"
#include "platform/windows/style/Style.h"

#include "platform/windows/dialogs/TextInputStyle.h"

#include <commctrl.h>
#include <uxtheme.h>

#include <algorithm>

namespace ui_style = kiki::native::ui_style;

namespace kiki::native::guest_system {
namespace {

void insertColumn(HWND list, int index, const wchar_t *title, int width) {
    LVCOLUMNW column{};
    column.mask = LVCF_TEXT | LVCF_WIDTH;
    column.pszText = const_cast<wchar_t *>(title);
    column.cx = width;
    ListView_InsertColumn(list, index, &column);
}

}  // namespace

int scaled(HWND window, int value) {
    return kiki::native::dpi_scaling::scaled(window, value);
}

HWND Window::Impl::add(const wchar_t *className, const wchar_t *text,
                       DWORD style, int id) const {
    return tool_chrome::addChild(window, instance, className, text, style, id);
}

void Window::Impl::createControls() {
    add(L"BUTTON", L"Pin window", BS_PUSHBUTTON, IdPin);
    add(L"BUTTON", L"Close window", BS_PUSHBUTTON, IdClose);
    add(L"BUTTON", L"Refresh", BS_PUSHBUTTON, IdRefresh);
    add(L"STATIC", L"Threads", SS_LEFT | SS_CENTERIMAGE, IdThreadHeading);
    add(L"STATIC", L"Memory regions", SS_LEFT | SS_CENTERIMAGE, IdRegionHeading);
    HWND processes = add(WC_LISTVIEWW, L"",
        LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP, IdProcesses);
    ListView_SetExtendedListViewStyle(
        processes, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    tool_chrome::applyListTheme(processes, brushes.theme());
    insertColumn(processes, 0, L"PROCESS", scaled(window, 95));
    insertColumn(processes, 1, L"TID", scaled(window, 60));
    insertColumn(processes, 2, L"THREAD", scaled(window, 130));
    insertColumn(processes, 3, L"STATE", scaled(window, 80));
    insertColumn(processes, 4, L"WAIT", scaled(window, 85));
    insertColumn(processes, 5, L"PC", scaled(window, 125));
    insertColumn(processes, 6, L"SYSCALLS", scaled(window, 90));
    HWND regionsList = add(WC_LISTVIEWW, L"",
        LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP, IdRegions);
    ListView_SetExtendedListViewStyle(
        regionsList, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
    tool_chrome::applyListTheme(regionsList, brushes.theme());
    insertColumn(regionsList, 0, L"START", scaled(window, 135));
    insertColumn(regionsList, 1, L"END", scaled(window, 135));
    insertColumn(regionsList, 2, L"SIZE", scaled(window, 90));
    insertColumn(regionsList, 3, L"ACCESS", scaled(window, 70));
    insertColumn(regionsList, 4, L"KIND", scaled(window, 100));
    insertColumn(regionsList, 5, L"NAME", scaled(window, 180));
    add(L"EDIT", L"0x0", ES_AUTOHSCROLL | WS_TABSTOP, IdAddress);
    add(L"EDIT", L"256", ES_NUMBER | ES_AUTOHSCROLL | WS_TABSTOP,
        IdLength);
    add(L"BUTTON", L"Read memory", BS_PUSHBUTTON, IdRead);
    HWND bytes = add(L"EDIT", L"",
        ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_BORDER |
            WS_VSCROLL | WS_TABSTOP, IdBytes);
    SendMessageW(bytes, EM_SETLIMITTEXT, 256 * 1024, 0);
    createFixedFont();
    add(L"BUTTON", L"Allow protected/code patch",
        BS_AUTOCHECKBOX | WS_TABSTOP, IdAllowProtected);
    add(L"BUTTON", L"Apply guarded edit", BS_PUSHBUTTON, IdApply);
    add(L"BUTTON", L"Undo last edit", BS_PUSHBUTTON, IdUndo);
    add(L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE, IdStatus);
    EnableWindow(GetDlgItem(window, IdApply), FALSE);
    EnableWindow(GetDlgItem(window, IdUndo), FALSE);
}

void Window::Impl::createFixedFont() {
    HFONT previous = fixedFont;
    fixedFont = ui_style::createPixelFont(-scaled(window, ui_style::font::compactBodyPixels), FW_NORMAL, ui_style::font::fixedFace);
    if (fixedFont)
        SendMessageW(GetDlgItem(window, IdBytes), WM_SETFONT,
                     reinterpret_cast<WPARAM>(fixedFont), TRUE);
    if (previous) DeleteObject(previous);
}

void Window::Impl::layout() const {
    if (!window) return;
    RECT client{};
    GetClientRect(window, &client);
    const int margin = scaled(window, ui_style::surface_style::tool::margin);
    const int gap = scaled(window, 10);
    const int buttonHeight = scaled(window, 34);
    const int header = tool_chrome::headerHeight(window);
    const int width = client.right - 2 * margin;
    tool_chrome::layoutHeaderIcons(window, client, IdPin, IdClose);
    const int actionsTop = header + margin;
    MoveWindow(GetDlgItem(window, IdRefresh), margin, actionsTop,
               scaled(window, 92), buttonHeight, TRUE);
    const int processHeight = scaled(window, 130);
    const int sectionHeight = scaled(window, 24);
    const int processTop = actionsTop + buttonHeight + gap + sectionHeight;
    MoveWindow(GetDlgItem(window, IdThreadHeading), margin, processTop - sectionHeight,
               width, sectionHeight, TRUE);
    MoveWindow(GetDlgItem(window, IdProcesses), margin, processTop,
               width, processHeight, TRUE);
    const int regionsTop = processTop + processHeight + gap + sectionHeight;
    MoveWindow(GetDlgItem(window, IdRegionHeading), margin, regionsTop - sectionHeight,
               width, sectionHeight, TRUE);
    const int centerHeight = std::max(
        scaled(window, 130),
        static_cast<int>(client.bottom - regionsTop - scaled(window, 250)) / 2);
    MoveWindow(GetDlgItem(window, IdRegions), margin, regionsTop,
               width, centerHeight, TRUE);
    for (int id : {IdProcesses, IdRegions}) {
        HWND list = GetDlgItem(window, id);
        const int last = id == IdProcesses ? 6 : 5;
        int occupied = 0;
        for (int column = 0; column < last; ++column)
            occupied += ListView_GetColumnWidth(list, column);
        RECT bounds{};
        GetClientRect(list, &bounds);
        ListView_SetColumnWidth(list, last,
            std::max(scaled(window, id == IdProcesses ? 90 : 180),
                     static_cast<int>(bounds.right) - occupied));
        tool_chrome::roundChildWindow(list, ui_style::field::corner);
    }
    const int editorTop = regionsTop + centerHeight + gap;
    MoveWindow(GetDlgItem(window, IdAddress), margin, editorTop,
               scaled(window, 180), buttonHeight, TRUE);
    MoveWindow(GetDlgItem(window, IdLength), margin + scaled(window, 190),
               editorTop, scaled(window, 90), buttonHeight, TRUE);
    for (int id : {IdAddress, IdLength}) {
        HWND edit = GetDlgItem(window, id);
        text_input_style::apply(edit);
        tool_chrome::roundChildWindow(edit, ui_style::field::corner);
    }
    MoveWindow(GetDlgItem(window, IdRead), margin + scaled(window, 290),
               editorTop, scaled(window, 120), buttonHeight, TRUE);
    MoveWindow(GetDlgItem(window, IdAllowProtected), margin + scaled(window, 425),
               editorTop, scaled(window, 230), buttonHeight, TRUE);
    MoveWindow(GetDlgItem(window, IdApply), client.right - margin - scaled(window, 300),
               editorTop, scaled(window, 170), buttonHeight, TRUE);
    MoveWindow(GetDlgItem(window, IdUndo), client.right - margin - scaled(window, 120),
               editorTop, scaled(window, 120), buttonHeight, TRUE);
    const int statusHeight = scaled(window, 46);
    const int bytesTop = editorTop + buttonHeight + gap;
    const int bytesBottom = client.bottom - margin - statusHeight;
    MoveWindow(GetDlgItem(window, IdBytes), margin, bytesTop,
               width, std::max(scaled(window, 72), bytesBottom - bytesTop), TRUE);
    MoveWindow(GetDlgItem(window, IdStatus), margin, bytesBottom + scaled(window, 4),
               width, statusHeight - scaled(window, 4), TRUE);
}

}  // namespace kiki::native::guest_system
