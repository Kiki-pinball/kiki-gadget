#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "platform/windows/style/SurfaceStyle.h"
#include "InsiderConnectedWindowDetail.h"
#include "platform/windows/style/Style.h"

#include <commctrl.h>

#include <algorithm>

namespace ui_style = kiki::native::ui_style;

namespace kiki::native::insider_connected {
namespace {

using tool_chrome::scaled;

void insertColumn(HWND list, int index, const wchar_t *title, int width) {
    LVCOLUMNW column{};
    column.mask = LVCF_TEXT | LVCF_WIDTH;
    column.pszText = const_cast<wchar_t *>(title);
    column.cx = width;
    ListView_InsertColumn(list, index, &column);
}

}  // namespace

Monitor::Impl::~Impl() {
    if (window) DestroyWindow(window);
    if (fixedFont) DeleteObject(fixedFont);
}

std::wstring Monitor::Impl::palette() const {
    return settings ? settings->launchpadPalette : L"purple";
}

bool Monitor::Impl::pinByDefault() const {
    return false;
}

void Monitor::Impl::applyTheme() {
    if (!window || !brushes.update(palette())) return;
    tool_chrome::applyFrame(window, brushes.theme());
    tool_chrome::applyListTheme(GetDlgItem(window, IdEvents),
                                brushes.theme());
    RedrawWindow(window, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW |
                     RDW_NOERASE);
}

void Monitor::Impl::setStatus(const std::wstring &text) const {
    if (window)
        tool_chrome::setTextIfChanged(GetDlgItem(window, IdStatus),
                                      text.c_str());
}

HWND Monitor::Impl::add(const wchar_t *className, const wchar_t *text,
                       DWORD style, int id) const {
    return tool_chrome::addChild(window, instance, className, text, style,
                                 id);
}

void Monitor::Impl::createControls() {
    add(L"BUTTON", L"Pin window", BS_PUSHBUTTON, IdPin);
    add(L"BUTTON", L"Close window", BS_PUSHBUTTON, IdClose);
    add(L"BUTTON", L"Refresh", BS_PUSHBUTTON, IdRefresh);
    add(L"BUTTON", L"Clear view", BS_PUSHBUTTON, IdClear);
    add(L"BUTTON", L"Export capture", BS_PUSHBUTTON, IdExport);
    HWND list = add(WC_LISTVIEWW, L"",
        LVS_REPORT | LVS_SINGLESEL | LVS_SHOWSELALWAYS | WS_TABSTOP,
        IdEvents);
    ListView_SetExtendedListViewStyle(
        list, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_GRIDLINES);
    insertColumn(list, 0, L"TIME", scaled(window, 92));
    insertColumn(list, 1, L"DIR", scaled(window, 58));
    insertColumn(list, 2, L"METHOD", scaled(window, 72));
    insertColumn(list, 3, L"CODE", scaled(window, 62));
    insertColumn(list, 4, L"ENDPOINT", scaled(window, 560));
    tool_chrome::applyListTheme(list, brushes.theme());
    add(L"EDIT", L"",
        ES_MULTILINE | ES_AUTOVSCROLL | ES_READONLY | WS_VSCROLL |
            WS_HSCROLL | WS_TABSTOP,
        IdDetail);
    createFixedFont();
    add(L"STATIC",
        L"Runtime traffic shown here is an in-process local simulation. "
        L"Gadget has no Connect implementation, opens no Stern network "
        L"connection, and sends none of these requests to the internet.",
        SS_LEFT | SS_NOPREFIX, IdNotice);
    add(L"STATIC", L"", SS_LEFT | SS_NOPREFIX, IdStatus);
}

void Monitor::Impl::createFixedFont() {
    HFONT previous = fixedFont;
    fixedFont = ui_style::createPixelFont(-scaled(window, ui_style::font::detailPixels), FW_NORMAL, ui_style::font::fixedFace);
    if (fixedFont)
        SendMessageW(GetDlgItem(window, IdDetail), WM_SETFONT,
                     reinterpret_cast<WPARAM>(fixedFont), TRUE);
    if (previous) DeleteObject(previous);
}

void Monitor::Impl::layout() const {
    if (!window) return;
    RECT client{};
    GetClientRect(window, &client);
    const int margin = scaled(window, ui_style::surface_style::tool::margin);
    const int gap = scaled(window, tool_chrome::kHeaderGap);
    const int buttonHeight = scaled(window, 38);
    const int width = std::max<LONG>(1, client.right - margin * 2);
    tool_chrome::layoutHeaderIcons(window, client, IdPin, IdClose);
    const int actionsTop = tool_chrome::headerHeight(window) + margin;
    int x = margin;
    for (const auto &[id, logicalWidth] : kActions) {
        MoveWindow(GetDlgItem(window, id), x, actionsTop,
                   scaled(window, logicalWidth), buttonHeight, TRUE);
        x += scaled(window, logicalWidth) + gap;
    }
    const int noticeHeight = scaled(window, 42);
    const int statusHeight = scaled(window, 40);
    const int statusTop = client.bottom - margin - statusHeight;
    const int noticeTop = actionsTop + buttonHeight + gap;
    const int listTop = noticeTop + noticeHeight + gap;
    const int contentHeight = std::max(1, statusTop - gap - listTop);
    const int listHeight = std::max(scaled(window, 120),
                                    contentHeight * 5 / 9);
    const int detailTop = listTop + listHeight + gap;
    HWND list = GetDlgItem(window, IdEvents);
    HWND detail = GetDlgItem(window, IdDetail);
    MoveWindow(list, margin, listTop, width, listHeight, TRUE);
    MoveWindow(detail, margin, detailTop, width,
               std::max(1, statusTop - gap - detailTop), TRUE);
    MoveWindow(GetDlgItem(window, IdNotice), margin, noticeTop, width,
               noticeHeight, TRUE);
    MoveWindow(GetDlgItem(window, IdStatus), margin, statusTop, width,
               statusHeight, TRUE);
    tool_chrome::roundChildWindow(list, ui_style::field::corner);
    tool_chrome::roundChildWindow(detail, ui_style::field::corner);
}

void Monitor::Impl::togglePinned() {
    if (!window) return;
    pinPreferenceExplicit = true;
    tool_chrome::setPinned(window, !tool_chrome::pinned(window));
    InvalidateRect(GetDlgItem(window, IdPin), nullptr, FALSE);
    savePlacement();
}

void Monitor::Impl::savePlacement() const {
    if (window && paths)
        tool_placement::save(window, *paths, kPlacementScope, kPlacementKey,
                             pinPreferenceExplicit);
}

}  // namespace kiki::native::insider_connected
