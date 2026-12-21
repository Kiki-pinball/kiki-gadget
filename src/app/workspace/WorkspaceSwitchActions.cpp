#include "WorkspaceWindowOperations.h"
#include "WorkspaceRomControls.h"
#include "platform/windows/InputMonitor.h"

namespace kiki::native::workspace {

bool localRomActive(const Context *context) {
    const auto *owner = context->owner;
    return rom_controls::available(owner->runtime && owner->runtime->running(),
        owner->remoteSession && owner->remoteSession->running());
}

void releaseRomControl(Context *context, int id) {
    if (!context->romPressed.erase(id)) return;
    KillTimer(context->window, id);
    auto *runtime = context->owner->runtime;
    if (!runtime || runtime->sessionId() != context->romControlsSession) return;
    std::wstring error;
    runtime->setSwitch(context->romSwitches.at(id), false, &error);
}

void pressRomControl(Context *context, int id) {
    const auto it = context->romSwitches.find(id);
    if (it == context->romSwitches.end() || !context->romControls || !localRomActive(context)) return;
    auto *runtime = context->owner->runtime;
    if (runtime->sessionId() != context->romControlsSession) return;
    SetFocus(context->window);
    releaseRomControl(context, id);
    std::wstring error;
    if (runtime->setSwitch(it->second, true, &error)) {
        context->romPressed.insert(id);
        if (!SetTimer(context->window, id, 100, nullptr)) releaseRomControl(context, id);
    }
}

void layoutRomControls(Context *context, const RECT &client) {
    context->romControlsHeight = 0;
    if (!context->romControls || client.right <= 0 || client.bottom <= 0) return;
    const int width = MulDiv(client.right, 96, GetDpiForWindow(context->window));
    context->romControlsHeight = scaled(context->window, rom_controls::height(width));
    for (int i = 0; i < static_cast<int>(rom_controls::buttons.size()); ++i) {
        const auto &spec = rom_controls::buttons[i];
        const HWND button = GetDlgItem(context->window, spec.id);
        const auto c = rom_controls::cell(width, i);
        tool_chrome::setTextIfChanged(button, width < 540 ? spec.compact : spec.label);
        MoveWindow(button, scaled(context->window, c.x),
            client.bottom - context->romControlsHeight + scaled(context->window, c.y),
            scaled(context->window, std::max(1, c.width)), scaled(context->window, c.height), TRUE);
    }
}

void setRomControls(Context *context, bool show) {
    if (show && !localRomActive(context)) return;
    while (!context->romPressed.empty()) releaseRomControl(context, *context->romPressed.begin());
    context->romSwitches.clear();
    std::vector<quick_switch::Candidate> candidates;
    if (show) {
        std::vector<advanced_session::SwitchInventoryEntry> inventory;
        std::wstring error;
        if (!context->owner->advancedSession ||
            !context->owner->advancedSession->switchInventory(&inventory, &error)) {
            notice::show(context->window, error.c_str(), L"Switch inventory is unavailable",
                         MB_OK | MB_ICONINFORMATION);
            return;
        }
        for (const auto &entry : inventory) candidates.push_back({entry.manualId, entry.name});
        context->romControlsSession = context->owner->runtime->sessionId();
    }
    context->romControls = show;
    for (const auto &spec : rom_controls::buttons) {
        HWND button = GetDlgItem(context->window, spec.id);
        if (show) {
            if (!button) {
                button = addChild(context, L"BUTTON", spec.label, BS_PUSHBUTTON, spec.id);
                addControlTooltip(context->window, button, spec.label);
            }
            const auto match = quick_switch::resolve(spec.action, candidates);
            if (match) context->romSwitches.emplace(spec.id, match->manualId);
            EnableWindow(button, match.has_value());
        }
        if (button) ShowWindow(button, show ? SW_SHOWNA : SW_HIDE);
    }
    layout(context);
    InvalidateRect(context->window, nullptr, FALSE);
}

void Windows::handleSwitchBinding(const std::wstring &binding) {
    if (bindings::capturing()) return;
    if (browserSwitchesActive()) {
        handleBrowserSwitchBinding(impl_.get(), binding);
        return;
    }
    auto *context = impl_->context(Kind::Switches);
    if (!context->window || !IsWindowVisible(context->window)) return;
    const bool connected = impl_->runtime && impl_->runtime->running();
    if (!connected && (!impl_->remoteSession || !impl_->remoteSession->snapshot().connected)) return;
    for (const auto &[manual, assigned] : context->switchBindings)
        if (bindings::conflicts(binding, assigned)) tapSwitch(context, manual.c_str());
}

bool switchAction(Context *context, const wchar_t *id, bool closed,
                  bool reportFailure) {
    if (!id || !*id) return false;
    bool accepted = false;
    if (context->owner->remoteSession) {
        const remote::Snapshot remoteState =
            context->owner->remoteSession->snapshot();
        if (remoteState.connected) {
            std::wstring error;
            const bool ok = context->owner->remoteSession->sendSwitch(
                id, closed ? "down" : "up", closed ? 120 : 0, &error);
            if (!ok && reportFailure)
                kiki::native::notice::show(context->window, error.c_str(),
                            L"Remote switch command rejected",
                            MB_OK | MB_ICONINFORMATION);
            accepted = ok;
            if (accepted) {
                if (closed) context->heldSwitches.insert(id);
                else context->heldSwitches.erase(id);
            }
            return accepted;
        }
    }
    if (!context->owner->runtime || !context->owner->runtime->running()) {
        if (reportFailure)
            kiki::native::notice::show(context->window,
                        L"Start a local ROM test or attach to a VPX-hosted session before sending switches.",
                        L"No connected Kiki session",
                        MB_OK | MB_ICONINFORMATION);
        return false;
    }
    std::wstring error;
    accepted = context->owner->runtime->setSwitch(id, closed, &error);
    if (!accepted && reportFailure)
        kiki::native::notice::show(context->window, error.c_str(), L"Switch command failed",
                    MB_OK | MB_ICONERROR);
    if (accepted) {
        if (closed) context->heldSwitches.insert(id);
        else context->heldSwitches.erase(id);
    }
    return accepted;
}

void tapSwitch(Context *context, const wchar_t *id) {
    if (!id || !*id) return;
    const remote::Snapshot remoteState = context->owner->remoteSession
        ? context->owner->remoteSession->snapshot() : remote::Snapshot{};
    if (remoteState.connected) {
        std::wstring error;
        if (!context->owner->remoteSession->sendSwitch(
                id, "tap", kSwitchPulseMilliseconds, &error))
            kiki::native::notice::show(context->window, error.c_str(),
                        L"Remote switch command rejected",
                        MB_OK | MB_ICONINFORMATION);
        return;
    }
    if (switchAction(context, id, true)) {
        context->heldSwitches.erase(id);
        context->pulsingSwitches.insert(id);
        SetTimer(context->window, kSwitchPulseTimer,
                 kSwitchPulseMilliseconds, nullptr);
    }
}

void tapQuickSwitch(Context *context, quick_switch::Action action) {
    std::vector<advanced_session::SwitchInventoryEntry> inventory;
    std::wstring error;
    if (!context->owner->advancedSession ||
        !context->owner->advancedSession->switchInventory(&inventory,
                                                          &error)) {
        kiki::native::notice::show(context->window, error.c_str(),
                    L"Switch inventory is unavailable",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    std::vector<quick_switch::Candidate> candidates;
    candidates.reserve(inventory.size());
    for (const auto &entry : inventory)
        candidates.push_back({entry.manualId, entry.name});
    const auto match = quick_switch::resolve(action, candidates);
    if (!match) {
        std::wstring message =
            std::wstring(L"Kiki could not identify the ordinary ") +
            quick_switch::actionName(action) +
            L" switch from this game's switch inventory. No switch was sent.";
        if (action == quick_switch::Action::Start)
            message += L" Tournament Start and other feature starts are "
                       L"intentionally not used.";
        kiki::native::notice::show(context->window, message.c_str(),
                    L"Quick switch is unavailable",
                    MB_OK | MB_ICONINFORMATION);
        return;
    }
    tapSwitch(context, match->manualId.c_str());
}

int fixedSwitchSlot(const std::wstring &manualId) {
    if (manualId.empty()) return -1;
    wchar_t *end = nullptr;
    if (manualId[0] == L'C' || manualId[0] == L'c') {
        const long extended = wcstol(manualId.c_str() + 1, &end, 10);
        if (!end || *end || extended < 1 || extended > 38) return -1;
        return 112 + static_cast<int>(extended) - 1;
    }
    const long numeric = wcstol(manualId.c_str(), &end, 10);
    if (!end || *end || numeric < 1 || numeric > 112) return -1;
    return static_cast<int>(numeric) - 1;
}

bool useFixedSwitchLayout(const Context *context) {
    return std::any_of(context->switchRows.begin(), context->switchRows.end(),
                       [](const RuntimeSwitchState &state) {
                           return !state.manualId.empty() &&
                                  (state.manualId[0] == L'C' ||
                                   state.manualId[0] == L'c');
                       });
}

}  // namespace kiki::native::workspace
