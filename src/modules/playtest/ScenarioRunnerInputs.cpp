#include "ScenarioRunner.h"

#include <algorithm>
#include <cwchar>
#include <regex>
#include <utility>

namespace kiki::native::playtest {

bool Runner::serviceSwitchTimeline(const Step &step, std::uint64_t nowMilliseconds) {
    std::wstring error;
    if (!timelineActive_) {
        if (step.switchTimeline.empty() || !operations_.readSwitchVisible || !operations_.setSwitch)
            return fail(L"This session cannot replay a switch recording.");
        // Validate every initial state before changing any switch. A recording
        // beginning with a release must not quietly replay from an open switch.
        std::map<std::wstring, bool> initial;
        for (const auto &edge : step.switchTimeline) {
            if (initial.count(edge.manualId)) continue;
            bool closed = false;
            if (!operations_.readSwitchVisible(edge.manualId, &closed, &error))
                return fail(L"Cannot verify starting switch state: " + error);
            if (closed == edge.closed)
                return fail(L"Starting state differs for switch " + edge.manualId +
                    L". Restore the recording's starting state or checkpoint first.");
            initial[edge.manualId] = closed;
        }
        timelineRestore_ = std::move(initial);
        timelineIndex_ = 0;
        timelineStartedMs_ = nowMilliseconds;
        timelineActive_ = true;
    }
    const auto elapsedUs = (nowMilliseconds - timelineStartedMs_) * 1000;
    bool changed = false;
    // Absolute offsets prevent timer jitter from accumulating at every edge.
    while (timelineIndex_ < step.switchTimeline.size() &&
           step.switchTimeline[timelineIndex_].atUs <= elapsedUs) {
        const auto &edge = step.switchTimeline[timelineIndex_];
        if (!operations_.setSwitch(edge.manualId, edge.closed, &error))
            return fail(L"Recorded switch failed (" + edge.manualId + L"): " + error);
        ++timelineIndex_;
        changed = true;
    }
    if (timelineIndex_ == step.switchTimeline.size() && elapsedUs >= step.timelineEndUs) {
        // Restore only the switches touched by this recording, including ones
        // originally held. Cancellation and failures take the same path.
        for (const auto &[id, closed] : timelineRestore_)
            if (!operations_.setSwitch(id, closed, &error))
                return fail(L"Could not restore switch " + id + L": " + error);
        timelineRestore_.clear();
        timelineActive_ = false;
        ++nextStepIndex_;
        nextActionAtMilliseconds_ = nowMilliseconds;
        return true;
    }
    return changed;
}

bool Runner::serviceBasicStep(const Step &step,
                              std::uint64_t nowMilliseconds) {
    if (step.kind == StepKind::Wait) {
        waiting_ = true;
        nextActionAtMilliseconds_ = nowMilliseconds +
            static_cast<std::uint64_t>(std::max(0, step.durationMs));
        return true;
    }

    std::wstring error;
    if (step.kind == StepKind::CheckpointSave ||
        step.kind == StepKind::CheckpointRestore ||
        step.kind == StepKind::CheckpointDrop) {
        bool completed = false;
        if (step.kind == StepKind::CheckpointSave &&
            operations_.saveCheckpoint)
            completed = operations_.saveCheckpoint(step.checkpointName, &error);
        else if (step.kind == StepKind::CheckpointRestore &&
                 operations_.restoreCheckpoint) {
            releaseEverySwitchOwnedByThisRun();
            completed = operations_.restoreCheckpoint(
                step.checkpointName, &error);
        } else if (step.kind == StepKind::CheckpointDrop &&
                   operations_.dropCheckpoint)
            completed = operations_.dropCheckpoint(step.checkpointName, &error);
        if (!completed) return fail(L"Checkpoint step failed: " + error);
        if (step.kind == StepKind::CheckpointRestore) {
            outputBookmarks_.clear();
            displayBookmarks_.clear();
        }
        checkpointCollectionChanged_ = true;
        ++nextStepIndex_;
        nextActionAtMilliseconds_ = nowMilliseconds;
        return true;
    }

    if (!operations_.setSwitch)
        return fail(L"The active session cannot accept switch input.");
    if (step.kind == StepKind::Pulse) {
        if (!operations_.setSwitch(step.manualId, true, &error))
            return fail(L"Switch pulse failed (" + step.manualId + L"): " + error);
        pulsingSwitch_ = step.manualId;
        pulseIsClosed_ = true;
        nextActionAtMilliseconds_ = nowMilliseconds +
            static_cast<std::uint64_t>(std::max(0, step.durationMs));
        return true;
    }
    if (!operations_.setSwitch(step.manualId, step.closed, &error))
        return fail(L"Switch state failed (" + step.manualId + L"): " + error);
    if (step.closed && !step.retainOnFailure) heldSwitches_.insert(step.manualId);
    else heldSwitches_.erase(step.manualId);
    ++nextStepIndex_;
    nextActionAtMilliseconds_ = nowMilliseconds +
        static_cast<std::uint64_t>(std::max(0, step.gapMs));
    return true;
}

}  // namespace kiki::native::playtest
