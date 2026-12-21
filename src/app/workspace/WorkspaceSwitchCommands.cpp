#include "WorkspaceWindowOperations.h"
#include "platform/windows/InputMonitor.h"
#include "platform/windows/dialogs/ChoiceDialog.h"

namespace kiki::native::workspace {

void handleSwitchCommand(Context *context, int id) {
    HWND window = context->window;
    wchar_t manual[64]{};
    GetWindowTextW(GetDlgItem(window, IdSwitch), manual,
                   static_cast<int>(std::size(manual)));
    if (id == IdSwitchHistory) {
        context->owner->switchHistory.toggle(context->owner->tableDirectory,
            context->owner->playfieldSettings.profileId);
    } else if (id == IdSwitchBinding) {
        if (!*manual) return;
        const std::wstring current = context->switchBindings[manual];
        const int choice = choice::show(window, L"Switch test keybinding",
            std::wstring(L"Switch ") + manual,
            L"Current: " + bindings::label(current) +
                L"\r\nPressing the key taps this switch while Switch Matrix is open. "
                L"Bindings are cleared when you choose a different game or close Gadget.",
            {{1, L"Assign a keyboard key", L""}, {2, L"Clear this binding", L""}}, 1);
        if (choice == 2) context->switchBindings.erase(manual);
        else if (choice == 1) {
            std::wstring binding;
            if (bindings::capture(window, false, &binding)) context->switchBindings[manual] = binding;
        }
        const auto found = context->switchBindings.find(manual);
        const std::wstring status = std::wstring(L"Switch ") + manual + L": " +
            bindings::label(found == context->switchBindings.end() ? L"" : found->second);
        SetWindowTextW(GetDlgItem(window, IdSwitchStatus), status.c_str());
    } else if (id == IdTap) {
        tapSwitch(context, manual);
    } else if (id == IdClose) switchAction(context, manual, true);
    else if (id == IdOpen) switchAction(context, manual, false);
    else if (id == IdStart)
        tapQuickSwitch(context, quick_switch::Action::Start);
    else if (id == IdCoin)
        tapQuickSwitch(context, quick_switch::Action::Coin);
    else if (id == IdService)
        tapQuickSwitch(context, quick_switch::Action::ServiceSelect);
    else if (id == IdBack)
        tapQuickSwitch(context, quick_switch::Action::ServiceBack);
    else if (id == IdMinus)
        tapQuickSwitch(context, quick_switch::Action::ServiceMinus);
    else if (id == IdPlus)
        tapQuickSwitch(context, quick_switch::Action::ServicePlus);
    else if (id == IdLeft)
        tapQuickSwitch(context, quick_switch::Action::LeftFlipper);
    else if (id == IdRight)
        tapQuickSwitch(context, quick_switch::Action::RightFlipper);
    else if (id == IdAction)
        tapQuickSwitch(context, quick_switch::Action::ActionButton);
    else if (id == IdOwnership && context->owner->remoteSession) {
        const remote::Snapshot state =
            context->owner->remoteSession->snapshot();
        std::wstring error;
        if (!context->owner->remoteSession->requestSwitchInput(
                !state.ownsSwitchInput, &error))
            kiki::native::notice::show(window, error.c_str(),
                        L"Switch ownership did not change",
                        MB_OK | MB_ICONINFORMATION);
    } else if (id == IdToolPalette) {
        context->owner->show(Kind::Palette);
    } else if (id == IdReleaseAll) {
        releaseRequestedSwitches(context);
    } else if (id == IdSwitchView) {
        const bool layoutView = context->owner->settings &&
            context->owner->settings->switchView == L"layout";
        context->hoveredSwitch = -1;
        SetWindowTextW(GetDlgItem(context->window, IdSwitchStatus),
                       context->switchStatus.c_str());
        setSwitchView(context, !layoutView, true);
    } else if (id == IdSwitchPlayfield &&
               context->kind == Kind::Switches) {
        context->showingSwitchPlayfield =
            !context->showingSwitchPlayfield;
        SetWindowTextW(GetDlgItem(window, IdSwitchPlayfield),
                       context->showingSwitchPlayfield
                           ? L"Matrix" : L"Playfield");
        ShowWindow(GetDlgItem(window, IdSwitchList),
                   context->showingSwitchPlayfield ? SW_HIDE : SW_SHOW);
        ShowWindow(GetDlgItem(window, IdSwitchGrid),
                   context->showingSwitchPlayfield ? SW_HIDE :
                   (context->owner->settings &&
                    context->owner->settings->switchView == L"layout")
                       ? SW_SHOW : SW_HIDE);
        InvalidateRect(window, nullptr, FALSE);
    }
}

}  // namespace kiki::native::workspace
