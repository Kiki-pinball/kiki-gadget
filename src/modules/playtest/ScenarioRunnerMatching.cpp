#include "ScenarioRunner.h"

#include <algorithm>
#include <cwchar>
#include <cerrno>
#include <cmath>
#include <regex>
#include <utility>

namespace kiki::native::playtest {

bool Runner::outputChangeMatchesPendingExpectation(
    const ObservedOutputChange &change) const {
    const auto same = [](const std::wstring &left, const std::wstring &right) {
        return _wcsicmp(left.c_str(), right.c_str()) == 0;
    };
    if (!same(change.kind, outputWaitKind_) ||
        (!same(change.manualId, outputWaitIdentity_) &&
         !same(change.name, outputWaitIdentity_)))
        return false;
    return outputValueMatchesExpectation(change.value, expectedOutputValue_);
}

bool Runner::displayTextSnapshotMatchesPendingExpectation(
    const ObservedDisplayTextSnapshot &snapshot) const {
    if (displayWaitPattern_.empty()) return true;
    try {
        const std::wregex pattern(displayWaitPattern_);
        return std::any_of(snapshot.items.begin(), snapshot.items.end(),
            [&](const std::wstring &item) {
                return std::regex_search(item, pattern);
            });
    } catch (const std::regex_error &) {
        return false;
    }
}

bool Runner::outputValueMatchesExpectation(
    double value, const std::wstring &expectation) const {
    if (_wcsicmp(expectation.c_str(), L"nonzero") == 0 ||
        expectation == L"*")
        return value != 0;
    wchar_t *end = nullptr;
    errno = 0;
    const double expected = std::wcstod(expectation.c_str(), &end);
    return end && end != expectation.c_str() && *end == L'\0' &&
           errno != ERANGE && std::isfinite(expected) && value == expected;
}

void Runner::replaceCurrentChoiceWithSelectedSwitchPath(
    const std::vector<TimedSwitch> &switches, int holdMilliseconds,
    int settleMilliseconds) {
    std::vector<Step> replacement;
    for (const TimedSwitch &selected : switches) {
        if (selected.beforeMs > 0)
            replacement.emplace_back(
                StepKind::Wait, std::wstring(), selected.beforeMs,
                0, false, std::wstring());
        replacement.emplace_back(
            StepKind::Pulse, selected.manualId, holdMilliseconds,
            0, false, std::wstring());
    }
    if (settleMilliseconds > 0)
        replacement.emplace_back(
            StepKind::Wait, std::wstring(), settleMilliseconds,
            0, false, std::wstring());
    const auto position = steps_.begin() +
        static_cast<std::ptrdiff_t>(nextStepIndex_);
    for (auto &step : replacement) step.eventIndex = position->eventIndex;
    steps_.erase(position);
    steps_.insert(steps_.begin() +
                      static_cast<std::ptrdiff_t>(nextStepIndex_),
                  replacement.begin(), replacement.end());
}

}  // namespace kiki::native::playtest
