#include "WorkspaceWindowOperations.h"

namespace kiki::native::workspace {

bool sameSwitchRows(const std::vector<RuntimeSwitchState> &left,
                    const std::vector<RuntimeSwitchState> &right) {
    if (left.size() != right.size()) return false;
    for (size_t index = 0; index < left.size(); ++index) {
        const auto &a = left[index];
        const auto &b = right[index];
        if (a.manualId != b.manualId || a.address != b.address ||
            a.name != b.name || a.desiredClosed != b.desiredClosed ||
            a.visibleClosed != b.visibleClosed ||
            a.stateKnown != b.stateKnown)
            return false;
    }
    return true;
}

bool sameSwitchIdentity(const std::vector<RuntimeSwitchState> &left,
                        const std::vector<RuntimeSwitchState> &right) {
    if (left.size() != right.size()) return false;
    for (size_t index = 0; index < left.size(); ++index) {
        const auto &a = left[index];
        const auto &b = right[index];
        if (a.manualId != b.manualId || a.address != b.address ||
            a.name != b.name)
            return false;
    }
    return true;
}

bool sameDeviceRows(const std::vector<remote::DeviceState> &left,
                    const std::vector<remote::DeviceState> &right) {
    if (left.size() != right.size()) return false;
    for (size_t index = 0; index < left.size(); ++index) {
        const auto &a = left[index];
        const auto &b = right[index];
        if (a.key != b.key || a.manualId != b.manualId ||
            a.address != b.address || a.name != b.name || a.kind != b.kind ||
            a.slot != b.slot || a.index != b.index || a.value != b.value ||
            a.active != b.active)
            return false;
    }
    return true;
}

void setSwitchStatus(Context *context, const std::wstring &status) {
    context->switchStatus = status;
    if (context->hoveredSwitch >= 0) return;
    HWND label = GetDlgItem(context->window, IdSwitchStatus);
    wchar_t current[512]{};
    GetWindowTextW(label, current, static_cast<int>(std::size(current)));
    if (status != current) SetWindowTextW(label, status.c_str());
}

void setSwitchView(Context *context, bool layoutView, bool persist) {
    if (!context || !context->window) return;
    ShowWindow(GetDlgItem(context->window, IdSwitchList),
               context->showingSwitchPlayfield || layoutView
                   ? SW_HIDE : SW_SHOW);
    ShowWindow(GetDlgItem(context->window, IdSwitchGrid),
               !context->showingSwitchPlayfield && layoutView
                   ? SW_SHOW : SW_HIDE);
    SetWindowTextW(GetDlgItem(context->window, IdSwitchView),
                   layoutView ? L"List view" : L"Layout view");
    if (context->owner->settings) {
        context->owner->settings->switchView =
            layoutView ? L"layout" : L"list";
        if (persist && context->owner->paths)
            workbench::saveSettings(*context->owner->paths,
                                    *context->owner->settings, nullptr);
    }
    InvalidateRect(GetDlgItem(context->window, IdSwitchGrid), nullptr, FALSE);
}

void populateSwitchMatrix(Context *context,
                          std::vector<RuntimeSwitchState> states,
                          const std::wstring &status) {
    HWND list = GetDlgItem(context->window, IdSwitchList);
    if (!list) return;
    setSwitchStatus(context, status);
    if (sameSwitchRows(context->switchRows, states)) return;
    if (sameSwitchIdentity(context->switchRows, states)) {
        const std::vector<RuntimeSwitchState> previous = context->switchRows;
        context->switchRows = std::move(states);
        int firstChanged = -1;
        int lastChanged = -1;
        SendMessageW(list, WM_SETREDRAW, FALSE, 0);
        for (size_t index = 0; index < context->switchRows.size(); ++index) {
            const auto &before = previous[index];
            const auto &after = context->switchRows[index];
            if (before.desiredClosed == after.desiredClosed &&
                before.visibleClosed == after.visibleClosed &&
                before.stateKnown == after.stateKnown)
                continue;
            wchar_t *requested = const_cast<wchar_t *>(
                after.desiredClosed ? L"HELD" : L"\u2014");
            wchar_t *visible = const_cast<wchar_t *>(
                !after.stateKnown ? L"unknown" :
                after.visibleClosed ? L"CLOSED" : L"open");
            ListView_SetItemText(list, static_cast<int>(index), 3, requested);
            ListView_SetItemText(list, static_cast<int>(index), 4, visible);
            if (firstChanged < 0) firstChanged = static_cast<int>(index);
            lastChanged = static_cast<int>(index);
        }
        SendMessageW(list, WM_SETREDRAW, TRUE, 0);
        if (firstChanged >= 0 && IsWindowVisible(list)) {
            RECT firstRect{};
            RECT lastRect{};
            if (ListView_GetItemRect(list, firstChanged, &firstRect,
                                     LVIR_BOUNDS) &&
                ListView_GetItemRect(list, lastChanged, &lastRect,
                                     LVIR_BOUNDS)) {
                RECT dirty{std::min(firstRect.left, lastRect.left),
                           std::min(firstRect.top, lastRect.top),
                           std::max(firstRect.right, lastRect.right),
                           std::max(firstRect.bottom, lastRect.bottom)};
                InvalidateRect(list, &dirty, FALSE);
            }
        }
        HWND grid = GetDlgItem(context->window, IdSwitchGrid);
        if (firstChanged >= 0 && IsWindowVisible(grid))
            InvalidateRect(grid, nullptr, FALSE);
        return;
    }
    context->hoveredSwitch = -1;
    wchar_t selectedId[128]{};
    const int selected = ListView_GetNextItem(list, -1, LVNI_SELECTED);
    if (selected >= 0)
        ListView_GetItemText(list, selected, 0, selectedId,
                             static_cast<int>(std::size(selectedId)));
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    ListView_DeleteAllItems(list);
    int selectedAfterRefresh = -1;
    for (size_t index = 0; index < states.size(); ++index) {
        const auto &state = states[index];
        const std::wstring &id = state.manualId;
        LVITEMW item{};
        item.mask = LVIF_TEXT;
        item.iItem = static_cast<int>(index);
        item.pszText = const_cast<wchar_t *>(id.c_str());
        const int row = ListView_InsertItem(list, &item);
        if (row < 0) continue;
        ListView_SetItemText(list, row, 1,
                            const_cast<wchar_t *>(state.address.c_str()));
        ListView_SetItemText(list, row, 2,
                            const_cast<wchar_t *>(state.name.c_str()));
        wchar_t *requested = const_cast<wchar_t *>(
            state.desiredClosed ? L"HELD" : L"\u2014");
        ListView_SetItemText(list, row, 3, requested);
        wchar_t *visible = const_cast<wchar_t *>(
            !state.stateKnown ? L"unknown" :
            state.visibleClosed ? L"CLOSED" : L"open");
        ListView_SetItemText(list, row, 4, visible);
        if (*selectedId && _wcsicmp(selectedId, id.c_str()) == 0)
            selectedAfterRefresh = row;
    }
    if (selectedAfterRefresh >= 0)
        ListView_SetItemState(list, selectedAfterRefresh,
                              LVIS_SELECTED | LVIS_FOCUSED,
                              LVIS_SELECTED | LVIS_FOCUSED);
    context->switchRows = std::move(states);
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    if (IsWindowVisible(list))
        RedrawWindow(list, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_NOERASE);
    HWND grid = GetDlgItem(context->window, IdSwitchGrid);
    if (IsWindowVisible(grid)) InvalidateRect(grid, nullptr, FALSE);
}

void refreshSwitchMatrix(Context *context) {
    if (!context || !context->window) return;
    const remote::Snapshot remoteState = context->owner->remoteSession
        ? context->owner->remoteSession->snapshot() : remote::Snapshot{};
    if (remoteState.connected) {
        std::vector<RuntimeSwitchState> states;
        states.reserve(remoteState.switches.size());
        for (const auto &remoteSwitch : remoteState.switches) {
            RuntimeSwitchState state;
            state.manualId = !remoteSwitch.manualId.empty()
                ? remoteSwitch.manualId : remoteSwitch.key;
            if (state.manualId.empty() || hiddenBoardJumper(state.manualId))
                continue;
            state.name = !remoteSwitch.name.empty()
                ? remoteSwitch.name : remoteSwitch.key;
            state.desiredClosed =
                context->heldSwitches.count(state.manualId) != 0;
            state.visibleClosed = remoteSwitch.active;
            state.stateKnown = remoteSwitch.stateKnown;
            states.push_back(std::move(state));
        }
        populateSwitchMatrix(
            context, std::move(states),
            std::to_wstring(remoteState.switches.size()) +
                L" switches from " + remoteState.profile +
                L" \u00b7 double-click to tap");
        return;
    }
    if (context->owner->runtime && context->owner->runtime->running()) {
        std::vector<RuntimeSwitchState> states;
        std::wstring error;
        if (context->owner->runtime->switchStates(&states, &error)) {
            const size_t count = states.size();
            populateSwitchMatrix(
                context, std::move(states),
                std::to_wstring(count) +
                    L" switches from the local ROM \u00b7 double-click to tap");
        } else
            populateSwitchMatrix(context, {}, error);
        return;
    }
    populateSwitchMatrix(context, {}, L"Attach to VPX or start a ROM test");
}

}  // namespace kiki::native::workspace
