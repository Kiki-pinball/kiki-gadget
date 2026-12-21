#pragma once
#include <algorithm>
#include <string>
#include <vector>

namespace kiki::native::launchpad {
// Browsing progress never changes the IC account used to log into a game.
inline std::string resolvePlayerSelection(const std::string &selected,
                                         const std::vector<std::string> &players,
                                         const std::string &active) {
    const auto exists = [&](const std::string &uuid) {
        return std::find(players.begin(), players.end(), uuid) != players.end();
    };
    if (exists(selected)) return selected;
    if (exists(active)) return active;
    return players.empty() ? std::string{} : players.front();
}
}
