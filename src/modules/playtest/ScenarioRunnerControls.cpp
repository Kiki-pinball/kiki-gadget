#include "ScenarioRunner.h"
#include <algorithm>
#include <cstdlib>
#include <regex>

namespace kiki::native::playtest {
namespace {
std::wregex expression(std::wstring pattern) {
    // Python's leading DOTALL flag is used for multiline menu cards.
    if (pattern.rfind(L"(?s)", 0) == 0) {
        pattern.erase(0, 4);
        bool escaped = false, inClass = false;
        std::wstring expanded;
        for (const auto ch : pattern) {
            if (!escaped && ch == L'[') inClass = true;
            if (!escaped && ch == L']') inClass = false;
            expanded += ch == L'.' && !escaped && !inClass ? L"[\\s\\S]" : std::wstring(1, ch);
            escaped = ch == L'\\' && !escaped;
        }
        pattern = std::move(expanded);
    }
    return std::wregex(pattern);
}
}

bool Runner::serviceControlStep(const Step &step, std::uint64_t now) {
    const auto advance = [&] { ++nextStepIndex_; nextActionAtMilliseconds_ = now; return true; };
    if (step.kind == StepKind::RequireRunning) {
        // start() and every service() already verify the running session.
        return advance();
    }
    try {
        if (step.kind == StepKind::Guard) {
            bool matched = false;
            if (step.conditionType == L"runtime_state") {
                matched = operations_.sessionIsAvailable && operations_.sessionIsAvailable();
            } else if (step.conditionType == L"device_count") {
                ObservedStartDiagnostics diagnostics;
                std::wstring error;
                if (!operations_.readStartDiagnostics || !operations_.readStartDiagnostics(&diagnostics, &error))
                    return fail(L"Ball-device guard evidence is unavailable: " + error);
                const auto device = std::find_if(diagnostics.devices.begin(), diagnostics.devices.end(),
                    [&](const auto &item) { return item.index == step.deviceIndex; });
                if (device == diagnostics.devices.end()) return fail(L"Ball-device guard references an unavailable device.");
                matched = device->count == step.expectedDeviceCount;
            } else if (step.conditionType == L"display_text") {
                if (!operations_.displayTextAfter) return fail(L"Display guard evidence is unavailable.");
                const auto history = operations_.displayTextAfter(0);
                if (!history.empty()) {
                    const auto pattern = expression(step.displayPattern);
                    for (const auto &text : history.back().items) matched |= std::regex_search(text, pattern);
                }
            } else {
                std::vector<double> values;
                std::wstring error;
                if (!operations_.readCurrentOutputValues ||
                    !operations_.readCurrentOutputValues(step.outputConditions, &values, &error) ||
                    values.size() != step.outputConditions.size())
                    return fail(L"Output guard evidence is unavailable: " + error);
                if (step.conditionType == L"output_rgb") {
                    if (values.size() != 3 || step.rgb.size() != 3) return fail(L"Invalid RGB guard.");
                    const auto peak = *std::max_element(values.begin(), values.end());
                    const auto reference = *std::max_element(step.rgb.begin(), step.rgb.end());
                    matched = peak >= step.minBrightness && reference > 0;
                    for (std::size_t i = 0; i < 3; ++i)
                        matched &= values[i] >= 0 && values[i] <= 255 && (step.rgb[i] == 0
                            ? values[i] == 0 : std::abs(values[i] * reference - step.rgb[i] * peak) <= reference);
                } else {
                    matched = !values.empty();
                    for (std::size_t i = 0; i < values.size(); ++i)
                        matched &= outputValueMatchesExpectation(values[i], step.outputConditions[i].expectedValue);
                }
            }
            if (step.requireLoopMatch && !matched) return fail(L"Loop stop condition was not reached within its bounded iterations.");
            if (step.guardMode == L"require" && !matched) return fail(L"Required playtest condition did not match.");
            const bool skip = (step.guardMode == L"skip_when" && matched) ||
                (step.guardMode == L"skip_unless" && !matched);
            if (!skip) return advance();
            do { ++nextStepIndex_; }
            while (nextStepIndex_ < steps_.size() && steps_[nextStepIndex_].eventIndex < step.skipToEvent);
            nextActionAtMilliseconds_ = now;
            return true;
        }
        if (!operations_.displayTextAfter) return fail(L"Display evidence is unavailable.");
        const auto history = operations_.displayTextAfter(0);
        if (step.kind == StepKind::InspectDisplay) {
            const auto pattern = expression(step.displayPattern);
            std::size_t count = 0;
            if (!history.empty()) for (const auto &text : history.back().items)
                count += std::regex_search(text, pattern);
            status_ = L"Observed " + std::to_wstring(count) + L" matching display text items.";
            return advance();
        }
        if (!cycle_.active) { cycle_ = {}; cycle_.active = true; cycle_.deadline = now + step.timeoutMs; }
        if (cycle_.closed) {
            std::wstring error;
            if (!operations_.setSwitch || !operations_.setSwitch(step.manualId, false, &error))
                return fail(L"Menu switch release failed: " + error);
            heldSwitches_.erase(step.manualId);
            cycle_.closed = false;
            nextActionAtMilliseconds_ = now + step.settleMs;
            return true;
        }
        if (!history.empty() && history.back().sequence != cycle_.sequence) {
            const auto &snapshot = history.back();
            if (!snapshot.ordered) return fail(L"Menu selection needs a complete display frame with unambiguous draw order.");
            const auto candidatesPattern = expression(step.candidatePattern);
            std::vector<std::wstring> candidates;
            for (const auto &text : snapshot.items)
                if (std::regex_search(text, candidatesPattern)) candidates.push_back(text);
            if (candidates.size() >= static_cast<std::size_t>(step.minCandidates)) {
                bool usable = true;
                if (!step.anchorPattern.empty()) {
                    const auto anchorPattern = expression(step.anchorPattern);
                    std::vector<std::size_t> anchors;
                    for (std::size_t i = 0; i < candidates.size(); ++i)
                        if (std::regex_search(candidates[i], anchorPattern)) anchors.push_back(i);
                    if (anchors.size() > 1) return fail(L"Menu heading is ambiguous.");
                    usable = anchors.size() == 1;
                    if (usable) {
                        std::rotate(candidates.begin(), candidates.begin() + anchors[0], candidates.end());
                        candidates.erase(candidates.begin());
                    }
                }
                if (usable && candidates.size() >= static_cast<std::size_t>(step.tailCount)) {
                    std::wstring selected;
                    for (auto i = candidates.size() - step.tailCount; i < candidates.size(); ++i) {
                        if (!selected.empty()) selected += L"\n";
                        selected += candidates[i];
                    }
                    if (!cycle_.pulses || selected != cycle_.previous) {
                        if (std::regex_search(selected, expression(step.displayPattern))) { cycle_ = {}; return advance(); }
                        if (cycle_.pulses >= step.maxCycleSteps) return fail(L"Menu selection exhausted its bounded steps.");
                        if (now + step.durationMs + step.settleMs > cycle_.deadline)
                            return fail(L"Menu selection deadline leaves no time for another step.");
                        std::wstring error;
                        if (!operations_.setSwitch || !operations_.setSwitch(step.manualId, true, &error))
                            return fail(L"Menu switch press failed: " + error);
                        heldSwitches_.insert(step.manualId);
                        cycle_.closed = true;
                        ++cycle_.pulses;
                        cycle_.previous = selected;
                        cycle_.sequence = snapshot.sequence;
                        nextActionAtMilliseconds_ = now + step.durationMs;
                        return true;
                    }
                }
            }
        }
        if (now >= cycle_.deadline) return fail(L"Timed out waiting for the selected menu item to change or match.");
        nextActionAtMilliseconds_ = now + 20;
        status_ = L"Waiting for menu selection";
        return true;
    } catch (const std::regex_error &) {
        return fail(L"Invalid playtest display expression.");
    }
}
} // namespace kiki::native::playtest
