#include "WorkspaceWindowOperations.h"
#include "../../modules/diagnostics/ic_player/IcPlayerStore.h"

namespace kiki::native::workspace {

void releasePlaytestSwitches(Context *context) {
    if (!context || !context->playtestRunner) return;
    context->playtestRunner->stop(context->playtestStatus);
}

void stopPlaytest(Context *context, const std::wstring &status) {
    if (!context) return;
    context->playtestAwaitingRom = false;
    if (context->playtestRunner) context->playtestRunner->stop(status);
    context->playtestStatus = status;
    setEnabledIfChanged(GetDlgItem(context->window, IdPlaytestStop), false);
    setEnabledIfChanged(GetDlgItem(context->window, IdPlaytestRun), true);
    setEnabledIfChanged(GetDlgItem(context->window, IdPlaytestRestartRun), true);
    updatePlaytestDetails(context);
}

void acknowledgePlaytestSession(Context *context) {
    auto *owner = context->owner;
    owner->lastRuntimeSessionId = owner->runtime->sessionId();
    if (!owner->runtimeSessionStartedAt) owner->runtimeSessionStartedAt = GetTickCount64();
    owner->secondDisplayAutoShown = false;
    for (auto &item : owner->contexts) {
        item.heldSwitches.clear();
        item.pulsingSwitches.clear();
        item.checkpointNames.clear();
        item.lastSecondarySequence = 0;
        if (item.window && usesNativeFrame(item.kind))
            InvalidateRect(item.window, nullptr, FALSE);
    }
}

void beginPlaytest(Context *context, bool restart) {
    if (!context) return;
    const advanced_session::State sessionState =
        context->owner->advancedSession
        ? context->owner->advancedSession->state()
        : advanced_session::State{};
    if (sessionState.mode == advanced_session::Mode::None) {
        if (!selectIdlePlaytestGame(context)) return;
        if (!context->owner->startPlaytestGame) return;
        const int selected = static_cast<int>(SendMessageW(
            GetDlgItem(context->window, IdPlaytestScenario), CB_GETCURSEL, 0, 0));
        if (selected < 0 || static_cast<size_t>(selected) >= context->scenarios.size()) return;
        context->pendingPlaytestId = context->scenarios[static_cast<size_t>(selected)].id;
        context->pendingPlaytestAction = childText(context->window, IdPlaytestAction);
        context->playtestAwaitingRom = true;
        context->playtestStatus = L"Starting the selected game's ROM for this playtest...";
        context->playtestStartRequestInProgress = true;
        context->owner->startPlaytestGame();
        context->playtestStartRequestInProgress = false;
        updatePlaytestDetails(context);
        return;
    }
    const int scenarioIndex = static_cast<int>(SendMessageW(
        GetDlgItem(context->window, IdPlaytestScenario), CB_GETCURSEL, 0, 0));
    const int actionIndex = static_cast<int>(SendMessageW(
        GetDlgItem(context->window, IdPlaytestAction), CB_GETCURSEL, 0, 0));
    if (scenarioIndex < 0 || actionIndex < 0 ||
        static_cast<size_t>(scenarioIndex) >= context->scenarios.size() ||
        static_cast<size_t>(actionIndex) >=
            context->scenarios[static_cast<size_t>(scenarioIndex)].actions.size()) {
        context->playtestStatus = L"Choose an available scenario and action before running.";
        updatePlaytestDetails(context);
        return;
    }
    if (!playtest::isCompatible(context->scenarios[static_cast<size_t>(scenarioIndex)],
                                playtestProfile(context))) {
        context->playtestStatus = L"This test is for another game or software version. Select a compatible test before running.";
        updatePlaytestDetails(context);
        return;
    }
    stopPlaytest(context, L"");
    if (restart) {
        if (sessionState.mode != advanced_session::Mode::LocalRuntime) {
            context->playtestStatus =
                L"Restart & Run is available only for a locally owned ROM session. Use Run for an attached VPX session.";
            updatePlaytestDetails(context);
            return;
        }
        context->owner->runtime->stop();
        std::wstring error;
        const ic::Identity player = context->owner->paths
            ? ic::activePlayerIdentity(*context->owner->paths)
            : ic::Identity{};
        if (!context->owner->paths || !context->owner->launchSettings ||
            !context->owner->runtime->start(
                *context->owner->paths, *context->owner->launchSettings,
                context->owner->log, &error, player.uuid, player.name)) {
            context->playtestStatus = L"Restart failed: " + error;
            updatePlaytestDetails(context);
            return;
        }
        acknowledgePlaytestSession(context);
        context->owner->show(Kind::Rom);
    }
    const auto &scenario = context->scenarios[static_cast<size_t>(scenarioIndex)];
    const auto &action = scenario.actions[static_cast<size_t>(actionIndex)];
    std::wstring startError;
    if (!context->playtestRunner ||
        !context->playtestRunner->start(action, GetTickCount64(), &startError)) {
        context->playtestStatus = L"Could not start: " + startError;
        updatePlaytestDetails(context);
        return;
    }
    context->playtestStatus =
        (restart ? L"Restarted and running: " : L"Running: ") +
        scenario.name + L" / " + action.name;
    setEnabledIfChanged(GetDlgItem(context->window, IdPlaytestStop), true);
    setEnabledIfChanged(GetDlgItem(context->window, IdPlaytestRun), false);
    setEnabledIfChanged(GetDlgItem(context->window, IdPlaytestRestartRun), false);
    updatePlaytestDetails(context);
    context->owner->logLine(L"playtest started: " + scenario.name + L" / " +
                            action.name);
}

void servicePlaytest(Context *context) {
    // Startup can open a modal setup prompt whose nested message loop services timers.
    if (context && context->playtestStartRequestInProgress) return;
    if (context && context->playtestAwaitingRom) {
        const int selected = static_cast<int>(SendMessageW(
            GetDlgItem(context->window, IdPlaytestScenario), CB_GETCURSEL, 0, 0));
        if (selected < 0 || static_cast<size_t>(selected) >= context->scenarios.size() ||
            context->scenarios[static_cast<size_t>(selected)].id != context->pendingPlaytestId ||
            childText(context->window, IdPlaytestAction) != context->pendingPlaytestAction) {
            stopPlaytest(context, L"The selected test changed during startup. Choose the test and Run again.");
            return;
        }
        const auto state = context->owner->advancedSession->state();
        if (state.mode == advanced_session::Mode::LocalRuntime) {
            context->playtestAwaitingRom = false;
            beginPlaytest(context, false);
        } else if (state.mode != advanced_session::Mode::None ||
                   !context->owner->playtestGameStarting ||
                   !context->owner->playtestGameStarting()) {
            stopPlaytest(context, L"The ROM did not start, or startup was cancelled. Check the main window's startup message and try Run again.");
        }
        return;
    }
    if (!context || !context->playtestRunner ||
        !context->playtestRunner->running()) return;
    if (!context->playtestRunner->service(GetTickCount64())) return;
    context->playtestStatus = context->playtestRunner->status();
    if (context->playtestRunner->takeCheckpointCollectionChanged()) {
        context->checkpointNames.clear();
        refreshCheckpointControls(context);
    }
    if (!context->playtestRunner->running()) {
        context->owner->logLine(L"playtest finished: " +
                                context->playtestStatus);
        setEnabledIfChanged(GetDlgItem(context->window, IdPlaytestStop), false);
        setEnabledIfChanged(GetDlgItem(context->window, IdPlaytestRun), true);
        setEnabledIfChanged(
            GetDlgItem(context->window, IdPlaytestRestartRun), true);
    }
    updatePlaytestDetails(context);
}

}  // namespace kiki::native::workspace
