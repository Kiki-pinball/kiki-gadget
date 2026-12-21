#pragma once
#include "ScoreHistory.h"

namespace kiki::native::scores {
// Search only known state containers, including old ROM versions. Never walk
// table assets, extraction folders, backups, or redirected directories.
std::vector<HistorySource> discoverHistorySources(
    const std::vector<HistorySource> &known,
    const std::vector<std::filesystem::path> &stateRoots,
    const std::atomic<bool> &cancel);
}
