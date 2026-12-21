#include "WorkspaceWindowOperations.h"
#include "modules/workspace/presentation/PlaytestPanelState.h"

namespace kiki::native::workspace {

void updatePlaytestDetails(Context *context) {
    if (!context || context->kind != Kind::Playtests || !context->window) return;
    const int scenarioIndex = static_cast<int>(SendMessageW(
        GetDlgItem(context->window, IdPlaytestScenario), CB_GETCURSEL, 0, 0));
    const int actionIndex = static_cast<int>(SendMessageW(
        GetDlgItem(context->window, IdPlaytestAction), CB_GETCURSEL, 0, 0));
    const bool running = context->playtestAwaitingRom ||
        (context->playtestRunner && context->playtestRunner->running());
    const bool idle = !context->owner->advancedSession ||
        context->owner->advancedSession->state().mode == advanced_session::Mode::None;
    const bool compatible = scenarioIndex >= 0 &&
        static_cast<size_t>(scenarioIndex) < context->scenarios.size() &&
        playtest::isCompatible(context->scenarios[static_cast<size_t>(scenarioIndex)],
                               playtestProfile(context));
    const auto selection = playtest_panel::selection(
        context->scenarios, scenarioIndex, actionIndex, running, compatible, idle);
    setEnabledIfChanged(GetDlgItem(context->window, IdPlaytestStop), running);
    for (const int id : {IdPlaytestRun, IdPlaytestRestartRun})
        setEnabledIfChanged(GetDlgItem(context->window, id), selection.canRun);
    for (const int id : {IdPlaytestScope, IdPlaytestReload, IdPlaytestNew,
                         IdCheckpointSave, IdCheckpointRestore, IdCheckpointDrop})
        setEnabledIfChanged(GetDlgItem(context->window, id), !running &&
            ((id != IdCheckpointRestore && id != IdCheckpointDrop) ||
             !context->checkpointNames.empty()));
    setEnabledIfChanged(GetDlgItem(context->window, IdPlaytestScenario),
                        !running && !context->scenarios.empty());
    setEnabledIfChanged(GetDlgItem(context->window, IdPlaytestAction),
                        !running && selection.hasAction);
    std::wstring text =
        L"Playtests replay switch inputs and check game responses. Read the selected test's requirements, then Run. Switch Matrix opens manual controls; Device Inventory shows live feedback.\r\n\r\n";
    if (!selection.hasScenario)
        text += playtest_panel::emptyCatalogText(playtestProfile(context));
    else {
        const auto &scenario = context->scenarios[static_cast<size_t>(scenarioIndex)];
        if (!compatible && !idle)
            text += L"VIEW ONLY: this test targets another game or software version.\r\n";
        text += scenario.name + L"\r\nFor: ";
        if (scenario.profiles.empty()) text += L"Shared routine; see requirements below.";
        else for (size_t i = 0; i < scenario.profiles.size(); ++i)
            text += (i ? L", " : L"") + scenario.profiles[i];
        text += L"\r\n" + scenario.description;
        if (selection.hasAction) {
            const auto &action = scenario.actions[static_cast<size_t>(actionIndex)];
            if (!action.description.empty() && action.description != scenario.description)
                text += L"\r\n\r\n" + action.description;
            if (!action.unsupportedCommands.empty())
                text += L"\r\nUnavailable: this action contains unsupported commands.";
        }
        text += L"\r\n\r\nWhen stopped, choosing a test selects its installed game and Run starts its ROM. With a session running, Run uses that session. Restart & Run boots again; use it only for routes that prepare from boot. Checkpoints last only in this session. New Template creates an editable file under kiki\\playtests; save changes and Reload.";
        text += L"\r\nSource: " + scenario.source;
    }
    setTextIfChanged(GetDlgItem(context->window, IdPlaytestDescription), text.c_str());
    setTextIfChanged(GetDlgItem(context->window, IdPlaytestDetail),
        context->playtestStatus.empty() ? L"No test has run yet." : context->playtestStatus.c_str());
}

std::wstring childText(HWND parent, int id) {
    HWND child = GetDlgItem(parent, id);
    const int length = GetWindowTextLengthW(child);
    std::vector<wchar_t> buffer(static_cast<size_t>(length) + 1u);
    GetWindowTextW(child, buffer.data(), static_cast<int>(buffer.size()));
    return buffer.data();
}

void refreshCheckpointControls(Context *context) {
    if (!context || !context->window || context->kind != Kind::Playtests)
        return;
    std::wstring error;
    std::vector<std::wstring> names = context->owner->advancedSession
        ? context->owner->advancedSession->checkpointNames(&error)
        : std::vector<std::wstring>{};
    if (names == context->checkpointNames) return;
    const std::wstring selected = childText(context->window, IdCheckpointList);
    context->checkpointNames = std::move(names);
    HWND list = GetDlgItem(context->window, IdCheckpointList);
    SendMessageW(list, CB_RESETCONTENT, 0, 0);
    int selectedIndex = -1;
    for (size_t index = 0; index < context->checkpointNames.size(); ++index) {
        SendMessageW(list, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(
                         context->checkpointNames[index].c_str()));
        if (context->checkpointNames[index] == selected)
            selectedIndex = static_cast<int>(index);
    }
    if (selectedIndex < 0 && !context->checkpointNames.empty()) selectedIndex = 0;
    if (selectedIndex >= 0) SendMessageW(list, CB_SETCURSEL, selectedIndex, 0);
    const bool available = !context->checkpointNames.empty();
    setEnabledIfChanged(GetDlgItem(context->window, IdCheckpointRestore), available);
    setEnabledIfChanged(GetDlgItem(context->window, IdCheckpointDrop), available);
}

void saveCheckpoint(Context *context) {
    const std::wstring name = childText(context->window, IdCheckpointName);
    if (!checkpoint::isValidName(name)) {
        context->playtestStatus = checkpoint::nameRequirements();
        updatePlaytestDetails(context);
        return;
    }
    std::wstring error;
    if (!context->owner->advancedSession ||
        !context->owner->advancedSession->saveCheckpoint(name, &error))
        context->playtestStatus = L"Checkpoint save failed: " + error;
    else
        context->playtestStatus = L"Saved checkpoint: " + name;
    context->checkpointNames.clear();
    refreshCheckpointControls(context);
    updatePlaytestDetails(context);
}

void restoreCheckpoint(Context *context) {
    const std::wstring name = childText(context->window, IdCheckpointList);
    std::wstring error;
    releasePlaytestSwitches(context);
    if (!context->owner->advancedSession ||
        !context->owner->advancedSession->restoreCheckpoint(name, &error))
        context->playtestStatus = L"Checkpoint restore failed: " + error;
    else {
        context->playtestStatus = L"Restored checkpoint: " + name;
    }
    updatePlaytestDetails(context);
}

void dropCheckpoint(Context *context) {
    const std::wstring name = childText(context->window, IdCheckpointList);
    std::wstring error;
    if (!context->owner->advancedSession ||
        !context->owner->advancedSession->dropCheckpoint(name, &error))
        context->playtestStatus = L"Checkpoint drop failed: " + error;
    else
        context->playtestStatus = L"Dropped checkpoint: " + name;
    context->checkpointNames.clear();
    refreshCheckpointControls(context);
    updatePlaytestDetails(context);
}

}  // namespace kiki::native::workspace
