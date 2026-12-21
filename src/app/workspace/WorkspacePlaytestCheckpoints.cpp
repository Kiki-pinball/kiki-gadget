#include "WorkspaceWindowOperations.h"
#include "modules/workspace/presentation/PlaytestPanelState.h"

#include <optional>

namespace kiki::native::workspace {
namespace {

advanced_session::DiagnosticState checkpointState(Context *context) {
    auto *session = context->owner->advancedSession.get();
    return session ? session->diagnosticState(remote::DiagnosticView::Checkpoints)
                   : advanced_session::DiagnosticState{};
}

void enableCheckpoints(Context *context, const advanced_session::DiagnosticState &state) {
    const bool idle = !context->playtestAwaitingRom &&
        !(context->playtestRunner && context->playtestRunner->running());
    const bool enabled = idle && state.supported;
    const bool selected = enabled && !context->checkpointNames.empty();
    setEnabledIfChanged(GetDlgItem(context->window, IdCheckpointSave), enabled);
    setEnabledIfChanged(GetDlgItem(context->window, IdCheckpointRestore), selected);
    setEnabledIfChanged(GetDlgItem(context->window, IdCheckpointDrop), selected);
}

}  // namespace

void updatePlaytestDetails(Context *context) {
    if (!context || context->kind != Kind::Playtests || !context->window) return;
    const int scenarioIndex = static_cast<int>(SendMessageW(
        GetDlgItem(context->window, IdPlaytestScenario), CB_GETCURSEL, 0, 0));
    const int actionIndex = static_cast<int>(SendMessageW(
        GetDlgItem(context->window, IdPlaytestAction), CB_GETCURSEL, 0, 0));
    const bool running = context->playtestAwaitingRom ||
        (context->playtestRunner && context->playtestRunner->running());
    const auto state = checkpointState(context);
    const bool idle = state.mode == advanced_session::Mode::None;
    const bool compatible = scenarioIndex >= 0 &&
        static_cast<size_t>(scenarioIndex) < context->scenarios.size() &&
        playtest::isCompatible(context->scenarios[static_cast<size_t>(scenarioIndex)],
                               playtestProfile(context));
    const auto selection = playtest_panel::selection(
        context->scenarios, scenarioIndex, actionIndex, running, compatible, idle);
    setEnabledIfChanged(GetDlgItem(context->window, IdPlaytestStop), running);
    for (const int id : {IdPlaytestRun, IdPlaytestRestartRun})
        setEnabledIfChanged(GetDlgItem(context->window, id), selection.canRun);
    for (const int id : {IdPlaytestScope, IdPlaytestReload, IdPlaytestNew})
        setEnabledIfChanged(GetDlgItem(context->window, id), !running);
    enableCheckpoints(context, state);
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

namespace {

void showCheckpointNames(Context *context, std::vector<std::wstring> names,
                         const std::wstring &placeholder = {}) {
    HWND list = GetDlgItem(context->window, IdCheckpointList);
    const auto count = SendMessageW(list, CB_GETCOUNT, 0, 0);
    // The workspace may clear its cached names on a session transition while
    // the native combo still displays the previous game's selected entry.
    if (names == context->checkpointNames &&
        ((!names.empty() && count == static_cast<LRESULT>(names.size())) ||
         (names.empty() && count == 0 && placeholder.empty()) ||
         (names.empty() && count == 1 && childText(context->window, IdCheckpointList) == placeholder)))
        return;
    const auto selected = childText(context->window, IdCheckpointList);
    context->checkpointNames = std::move(names);
    SendMessageW(list, CB_RESETCONTENT, 0, 0);
    int selectedIndex = -1;
    for (const auto &name : context->checkpointNames) {
        const auto row = SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(name.c_str()));
        if (name == selected) selectedIndex = static_cast<int>(row);
    }
    if (context->checkpointNames.empty() && !placeholder.empty())
        SendMessageW(list, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(placeholder.c_str()));
    if (!context->checkpointNames.empty() || !placeholder.empty())
        SendMessageW(list, CB_SETCURSEL, selectedIndex < 0 ? 0 : selectedIndex, 0);
    setEnabledIfChanged(list, !context->checkpointNames.empty());
}

bool refreshNames(Context *context, const advanced_session::DiagnosticState &state) {
    auto *session = context->owner->advancedSession.get();
    bool sameSession = session && session->observeCheckpointSession(state);
    if (!session || !state.supported) {
        showCheckpointNames(context, {}, state.mode == advanced_session::Mode::None
            ? L"No active session" : L"Checkpoints unavailable");
    } else if (state.mode == advanced_session::Mode::AttachedVpx) {
        auto poll = session->pollDiagnostic(remote::DiagnosticView::Checkpoints, state.generation);
        using Status = remote::DiagnosticPoll::Status;
        if (poll.status == Status::Unavailable) {
            sameSession = false;
            showCheckpointNames(context, {}, L"Checkpoints unavailable");
        } else if (poll.status == Status::Reset)
            showCheckpointNames(context, {}, L"Refreshing checkpoints...");
        else if (poll.data) {
            if (!poll.data->error.empty())
                showCheckpointNames(context, {}, poll.data->error);
            else
                showCheckpointNames(context, std::move(poll.data->checkpoints));
        }
    } else {
        auto *local = session->localRuntime();
        if (local && local->sessionId() == state.generation)
            showCheckpointNames(context, local->checkpointNames());
        else {
            sameSession = false;
            showCheckpointNames(context, {});
        }
    }
    enableCheckpoints(context, state);
    return sameSession;
}

// Revalidate the displayed selection before a synchronous user command. An
// arriving hello may already have superseded this window's last timer tick.
std::optional<advanced_session::Session> checkpointTarget(Context *context,
                                                         const std::wstring *selected) {
    auto *session = context->owner->advancedSession.get();
    if (!session || context->playtestAwaitingRom ||
        (context->playtestRunner && context->playtestRunner->running())) return {};
    const auto state = checkpointState(context);
    if (!refreshNames(context, state)) return {};
    if (selected && (context->checkpointNames.empty() ||
                     childText(context->window, IdCheckpointList) != *selected)) return {};
    return session->forObservation(state.mode, state.generation);
}

}  // namespace

void refreshCheckpointControls(Context *context) {
    if (!context || !context->window || context->kind != Kind::Playtests || IsIconic(context->window))
        return;
    refreshNames(context, checkpointState(context));
}

void saveCheckpoint(Context *context) {
    const std::wstring name = childText(context->window, IdCheckpointName);
    if (!checkpoint::isValidName(name)) {
        context->playtestStatus = checkpoint::nameRequirements();
        updatePlaytestDetails(context);
        return;
    }
    std::wstring error;
    auto target = checkpointTarget(context, nullptr);
    if (!target)
        context->playtestStatus = L"The checkpoint session or selection changed. Refresh and try again.";
    else if (!target->saveCheckpoint(name, &error))
        context->playtestStatus = L"Checkpoint save failed: " + error;
    else
        context->playtestStatus = L"Saved checkpoint: " + name;
    refreshCheckpointControls(context);
    updatePlaytestDetails(context);
}

void restoreCheckpoint(Context *context) {
    const std::wstring name = childText(context->window, IdCheckpointList);
    std::wstring error;
    auto target = checkpointTarget(context, &name);
    if (target) releasePlaytestSwitches(context);
    if (!target)
        context->playtestStatus = L"The checkpoint session or selection changed. Refresh and try again.";
    else if (!target->restoreCheckpoint(name, &error))
        context->playtestStatus = L"Checkpoint restore failed: " + error;
    else {
        context->playtestStatus = L"Restored checkpoint: " + name;
    }
    refreshCheckpointControls(context);
    updatePlaytestDetails(context);
}

void dropCheckpoint(Context *context) {
    const std::wstring name = childText(context->window, IdCheckpointList);
    std::wstring error;
    auto target = checkpointTarget(context, &name);
    if (!target)
        context->playtestStatus = L"The checkpoint session or selection changed. Refresh and try again.";
    else if (!target->dropCheckpoint(name, &error))
        context->playtestStatus = L"Checkpoint drop failed: " + error;
    else
        context->playtestStatus = L"Dropped checkpoint: " + name;
    refreshCheckpointControls(context);
    updatePlaytestDetails(context);
}

}  // namespace kiki::native::workspace
