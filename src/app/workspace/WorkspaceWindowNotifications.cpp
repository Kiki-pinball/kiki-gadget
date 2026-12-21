#include "WorkspaceWindowOperations.h"
#include "platform/windows/style/SpecialtyColors.h"

namespace ui_style = kiki::native::ui_style;

namespace kiki::native::workspace {

bool handleWorkspaceNotify(Context *context, LPARAM lParam,
                           LRESULT *result) {
    HWND window = context->window;
    if (context->kind == Kind::Devices &&
        reinterpret_cast<NMHDR *>(lParam)->idFrom == IdDeviceList &&
        reinterpret_cast<NMHDR *>(lParam)->code == LVN_COLUMNCLICK) {
        toggleDeviceSort(
            context, reinterpret_cast<NMLISTVIEW *>(lParam)->iSubItem);
        *result = 0;
        return true;
    }
    if (context->kind == Kind::Devices &&
        reinterpret_cast<NMHDR *>(lParam)->idFrom == IdDeviceList &&
        reinterpret_cast<NMHDR *>(lParam)->code == NM_CUSTOMDRAW) {
        auto *draw = reinterpret_cast<NMLVCUSTOMDRAW *>(lParam);
        if (draw->nmcd.dwDrawStage == CDDS_PREPAINT) {
            *result = CDRF_NOTIFYITEMDRAW;
            return true;
        }
        if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT &&
            draw->nmcd.dwItemSpec < context->deviceRows.size()) {
            const ToolTheme theme = toolTheme(context);
            const auto &state = context->deviceRows[
                static_cast<size_t>(draw->nmcd.dwItemSpec)];
            const bool live = !context->deviceActivitySession.empty();
            const bool recent = live && context->deviceActivity.recent(state.key, GetTickCount64());
            draw->clrText = (live && state.active) || recent ? ui_style::device::activeText : theme.text;
            draw->clrTextBk = live && state.active
                ? mixColor(theme.accent, ui_style::device::activeHighlight, 35)
                : recent ? mixColor(theme.accent, theme.panel, 65) : theme.panel;
            *result = CDRF_NEWFONT;
            return true;
        }
    }
    if (context->kind == Kind::Switches &&
        reinterpret_cast<NMHDR *>(lParam)->idFrom == IdSwitchList) {
        const auto *notice = reinterpret_cast<NMHDR *>(lParam);
        if (notice->code == NM_CUSTOMDRAW) {
            auto *draw = reinterpret_cast<NMLVCUSTOMDRAW *>(lParam);
            if (draw->nmcd.dwDrawStage == CDDS_PREPAINT) {
                *result = CDRF_NOTIFYITEMDRAW;
                return true;
            }
            if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT &&
                draw->nmcd.dwItemSpec < context->switchRows.size()) {
                const auto &state = context->switchRows[
                    static_cast<size_t>(draw->nmcd.dwItemSpec)];
                const ToolTheme theme = toolTheme(context);
                if (state.visibleClosed) {
                    draw->clrText = ui_style::device::selectedRowText;
                    draw->clrTextBk = ui_style::device::selectedRow;
                } else if (state.desiredClosed) {
                    draw->clrText = theme.well;
                    draw->clrTextBk = theme.accent;
                } else {
                    draw->clrText = theme.text;
                    draw->clrTextBk = theme.panel;
                }
                *result = CDRF_NEWFONT;
                return true;
            }
        }
        if (notice->code == LVN_ITEMCHANGED ||
            notice->code == NM_DBLCLK) {
            HWND list = GetDlgItem(window, IdSwitchList);
            const int row = ListView_GetNextItem(list, -1,
                                                 LVNI_SELECTED);
            if (row >= 0) {
                wchar_t id[128]{};
                ListView_GetItemText(list, row, 0, id,
                                     static_cast<int>(std::size(id)));
                SetWindowTextW(GetDlgItem(window, IdSwitch), id);
                if (notice->code == NM_DBLCLK && *id)
                    tapSwitch(context, id);
            }
        }
        *result = 0;
        return true;
    }
    return false;
}

}  // namespace kiki::native::workspace
