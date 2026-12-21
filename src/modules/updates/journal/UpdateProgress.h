#pragma once

#include <cstdint>
#include <string>

namespace kiki::native::update_progress {

enum class Phase {
    CheckingFeed,
    VerifyingFeed,
    ComparingInstalled,
    Downloading,
    VerifyingPayload,
    PreparingRestart,
    Restarting,
};

struct State {
    Phase phase = Phase::CheckingFeed;
    std::wstring fileName;
    std::uint64_t completedBytes = 0;
    std::uint64_t totalBytes = 0;
};

bool isDeterminate(const State &state);
unsigned percentage(const State &state);
std::wstring description(const State &state);

}  // namespace kiki::native::update_progress
