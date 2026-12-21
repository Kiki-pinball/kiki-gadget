#include "ScenarioRunner.h"

#include <algorithm>
#include <cwchar>
#include <regex>
#include <utility>

namespace kiki::native::playtest {

bool Runner::serviceEvidenceStep(const Step &step,
                                 std::uint64_t nowMilliseconds) {
    if (step.kind == StepKind::MarkOutput) {
        if (!operations_.outputChangeCursor)
            return fail(L"The active session cannot bookmark output evidence.");
        outputBookmarks_[step.outputBookmark] =
            operations_.outputChangeCursor();
        ++nextStepIndex_;
        nextActionAtMilliseconds_ = nowMilliseconds;
        return true;
    }
    if (step.kind == StepKind::WaitOutput) {
        if (!operations_.outputChangeCursor ||
            (!operations_.outputChangesAfter && !operations_.readOutputChangesAfter))
            return fail(L"The active session cannot provide output evidence.");
        if (step.outputBookmark.empty())
            outputWaitAfterSequence_ = operations_.outputChangeCursor();
        else {
            const auto bookmark = outputBookmarks_.find(step.outputBookmark);
            if (bookmark == outputBookmarks_.end())
                return fail(L"Unknown output bookmark: " +
                            step.outputBookmark);
            outputWaitAfterSequence_ = bookmark->second;
        }
        outputWaitKind_ = step.outputKind;
        outputWaitIdentity_ = step.outputIdentity;
        expectedOutputValue_ = step.expectedOutputValue;
        outputWaitDeadlineMilliseconds_ = nowMilliseconds +
            static_cast<std::uint64_t>(std::max(0, step.timeoutMs));
        outputWaitIsActive_ = true;
        status_ = L"Waiting for " + outputWaitKind_ + L" " +
                  outputWaitIdentity_ + L" = " + expectedOutputValue_;
        return true;
    }
    if (step.kind == StepKind::MarkDisplay) {
        if (!operations_.displayTextCursor)
            return fail(L"The active session cannot bookmark display text.");
        displayBookmarks_[step.displayBookmark] =
            operations_.displayTextCursor();
        ++nextStepIndex_;
        nextActionAtMilliseconds_ = nowMilliseconds;
        return true;
    }
    if (step.kind == StepKind::WaitDisplay) {
        if (!operations_.displayTextCursor || !operations_.displayTextAfter)
            return fail(L"The active session cannot provide display-text evidence.");
        try {
            if (!step.displayPattern.empty())
                (void)std::wregex(step.displayPattern);
        } catch (const std::regex_error &) {
            return fail(L"Invalid display-text regular expression: " +
                        step.displayPattern);
        }
        displayWaitPattern_ = step.displayPattern;
        if (!step.displayBookmark.empty()) {
            const auto bookmark = displayBookmarks_.find(step.displayBookmark);
            if (bookmark == displayBookmarks_.end())
                return fail(L"Unknown display bookmark: " +
                            step.displayBookmark);
            displayWaitAfterSequence_ = bookmark->second;
        } else {
            displayWaitAfterSequence_ = operations_.displayTextCursor();
            if (step.includeLatestDisplay) {
                const auto history = operations_.displayTextAfter(0);
                if (!history.empty() &&
                    displayTextSnapshotMatchesPendingExpectation(
                        history.back())) {
                    ++nextStepIndex_;
                    nextActionAtMilliseconds_ = nowMilliseconds;
                    return true;
                }
            }
        }
        if (step.timeoutMs <= 0)
            return fail(step.displayPattern.empty()
                ? L"No semantic display text is available."
                : L"The current display text does not match: " +
                    step.displayPattern);
        displayWaitDeadlineMilliseconds_ = nowMilliseconds +
            static_cast<std::uint64_t>(step.timeoutMs);
        displayWaitIsActive_ = true;
        status_ = step.displayPattern.empty()
            ? L"Waiting for semantic display text"
            : L"Waiting for display text matching " + step.displayPattern;
        return true;
    }
    return false;
}

}  // namespace kiki::native::playtest
