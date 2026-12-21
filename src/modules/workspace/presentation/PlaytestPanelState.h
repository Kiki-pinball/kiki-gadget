#pragma once

#include "../../playtest/ScenarioCatalog.h"

namespace kiki::native::playtest_panel {

struct Selection {
    bool hasScenario = false;
    bool hasAction = false;
    bool canRun = false;
};

inline Selection selection(const std::vector<playtest::Scenario> &scenarios,
                           int scenarioIndex, int actionIndex, bool running,
                           bool compatible = true, bool sessionIdle = false) {
    Selection result;
    result.hasScenario = scenarioIndex >= 0 &&
        static_cast<size_t>(scenarioIndex) < scenarios.size();
    result.hasAction = result.hasScenario && actionIndex >= 0 &&
        static_cast<size_t>(actionIndex) <
            scenarios[static_cast<size_t>(scenarioIndex)].actions.size();
    result.canRun = result.hasAction && !running && (compatible || sessionIdle);
    return result;
}

inline std::wstring emptyCatalogText(const std::wstring &profile) {
    return L"No scripted playtests are available for " +
        (profile.empty() ? std::wstring(L"the selected game") : profile) +
        L". Tests are matched to the game and software version; Premium and LE share tests.\r\n\r\n"
        L"For manual testing, open Switch Matrix to tap, hold, or release "
        L"switches. Open Device Inventory to watch lamp and device states. "
        L"You can still save and restore checkpoints here.";
}

}  // namespace kiki::native::playtest_panel
