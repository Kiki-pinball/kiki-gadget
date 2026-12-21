#include "WorkspaceWindowOperations.h"
#include "modules/game_library/stern/SternGameCode.h"

namespace kiki::native::workspace {

bool selectIdlePlaytestGame(Context *context) {
    if (context->owner->advancedSession &&
        context->owner->advancedSession->state().mode != advanced_session::Mode::None)
        return true;
    const int selected = static_cast<int>(SendMessageW(
        GetDlgItem(context->window, IdPlaytestScenario), CB_GETCURSEL, 0, 0));
    if (selected < 0 || static_cast<size_t>(selected) >= context->scenarios.size()) return false;
    // Selecting the main tile can reload the catalog; do not retain a reference into it.
    const auto scenario = context->scenarios[static_cast<size_t>(selected)];
    std::wstring error;
    const bool selectedGame = context->owner->selectPlaytestGame &&
        context->owner->selectPlaytestGame(scenario, &error);
    if (!selectedGame) context->playtestStatus = error.empty()
        ? L"Select an installed game matching this test first." : error;
    else context->playtestStatus.clear();
    updatePlaytestDetails(context);
    return selectedGame;
}

std::wstring playtestProfile(Context *context) {
    if (context->owner->advancedSession) {
        const auto active = context->owner->advancedSession->state();
        if (!active.profile.empty()) return active.profile;
    }
    if (!context->owner->playfieldSettings.profileId.empty())
        return context->owner->playfieldSettings.profileId;
    return context->owner->launchSettings
        ? context->owner->launchSettings->profileId : L"";
}

void populatePlaytestActions(Context *context) {
    HWND actions = GetDlgItem(context->window, IdPlaytestAction);
    SendMessageW(actions, CB_RESETCONTENT, 0, 0);
    const int selected = static_cast<int>(SendMessageW(
        GetDlgItem(context->window, IdPlaytestScenario), CB_GETCURSEL, 0, 0));
    if (selected >= 0 && static_cast<size_t>(selected) < context->scenarios.size())
        for (const auto &action : context->scenarios[static_cast<size_t>(selected)].actions)
            SendMessageW(actions, CB_ADDSTRING, 0,
                         reinterpret_cast<LPARAM>(action.name.c_str()));
    const bool hasActions = SendMessageW(actions, CB_GETCOUNT, 0, 0) > 0;
    if (!hasActions)
        SendMessageW(actions, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(L"No actions available"));
    SendMessageW(actions, CB_SETCURSEL, 0, 0);
    setEnabledIfChanged(actions, hasActions);
    updatePlaytestDetails(context);
}

void reloadPlaytests(Context *context) {
    if (!context || context->kind != Kind::Playtests || !context->window) return;
    const int previousIndex = static_cast<int>(SendMessageW(
        GetDlgItem(context->window, IdPlaytestScenario), CB_GETCURSEL, 0, 0));
    const std::wstring previousId = previousIndex >= 0 &&
        static_cast<size_t>(previousIndex) < context->scenarios.size()
        ? context->scenarios[static_cast<size_t>(previousIndex)].id : L"";
    const std::wstring previousAction = childText(context->window, IdPlaytestAction);
    std::wstring warning;
    context->scenarios = playtest::load(
        context->owner->tableDirectory,
        playtestProfile(context),
        &warning, context->playtestAllGames
            ? playtest::CatalogScope::AllGames : playtest::CatalogScope::ThisGame);
    context->scenarios.erase(std::remove_if(context->scenarios.begin(), context->scenarios.end(),
        [](const auto &scenario) {
            return !scenario.profiles.empty() && std::all_of(
                scenario.profiles.begin(), scenario.profiles.end(),
                [](const auto &profile) { return stern::isSpike1Profile(profile); });
        }), context->scenarios.end());
    HWND scenarios = GetDlgItem(context->window, IdPlaytestScenario);
    SendMessageW(scenarios, CB_RESETCONTENT, 0, 0);
    for (const auto &scenario : context->scenarios)
        SendMessageW(scenarios, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(scenario.name.c_str()));
    if (context->scenarios.empty())
        SendMessageW(scenarios, CB_ADDSTRING, 0,
                     reinterpret_cast<LPARAM>(L"No tests for this game version"));
    int restored = 0;
    for (size_t i = 0; i < context->scenarios.size(); ++i)
        if (context->scenarios[i].id == previousId) { restored = static_cast<int>(i); break; }
    SendMessageW(scenarios, CB_SETCURSEL, restored, 0);
    setEnabledIfChanged(scenarios, !context->scenarios.empty());
    if (!warning.empty())
        context->playtestStatus = L"Catalog warning:\r\n" + warning;
    populatePlaytestActions(context);
    if (!context->scenarios.empty() && context->scenarios[restored].id == previousId) {
        const auto &actions = context->scenarios[restored].actions;
        for (size_t i = 0; i < actions.size(); ++i)
            if (actions[i].name == previousAction) {
                SendMessageW(GetDlgItem(context->window, IdPlaytestAction), CB_SETCURSEL, i, 0);
                break;
            }
    }
    updatePlaytestDetails(context);
}

}  // namespace kiki::native::workspace
