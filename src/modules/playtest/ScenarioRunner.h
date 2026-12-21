#pragma once

#include "ScenarioCatalog.h"
#include "ScenarioInputMapping.h"

#include <cstdint>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace kiki::native::playtest {

struct ObservedOutputChange {
    std::uint64_t sequence = 0;
    std::wstring kind;
    std::wstring manualId;
    std::wstring name;
    double value = 0;
};

struct ObservedDisplayTextSnapshot {
    std::uint64_t sequence = 0;
    std::vector<std::wstring> items;
    bool ordered = false;
};

struct ObservedBallDeviceCount {
    std::uint32_t index = 0;
    std::uint32_t count = 0;
    std::wstring name;
};

struct ObservedStartDiagnostics {
    std::uint32_t phaseMask = 0;
    std::vector<ObservedBallDeviceCount> devices;
};

struct ObservedScenarioHealth {
    bool conclusive = false;
    std::vector<std::wstring> losses;
};

struct ObservedProfileProbe {
    bool conclusive = false;
    bool found = false;
    bool valid = false;
    std::uint32_t value = 0;
    std::wstring label;
};

struct RunnerOperations {
    std::function<bool()> sessionIsAvailable;
    std::function<bool(const std::wstring &, bool, std::wstring *)> setSwitch;
    std::function<bool(const std::wstring &, std::wstring *)> saveCheckpoint;
    std::function<bool(const std::wstring &, std::wstring *)> restoreCheckpoint;
    std::function<bool(const std::wstring &, std::wstring *)> dropCheckpoint;
    std::function<std::uint64_t()> outputChangeCursor;
    std::function<std::vector<ObservedOutputChange>(std::uint64_t)>
        outputChangesAfter;
    std::function<std::uint64_t()> displayTextCursor;
    std::function<std::vector<ObservedDisplayTextSnapshot>(std::uint64_t)>
        displayTextAfter;
    std::function<bool(ObservedStartDiagnostics *, std::wstring *)>
        readStartDiagnostics;
    std::function<bool(const std::wstring &, const std::wstring &,
                       double *, std::wstring *)> readCurrentOutputValue;
    std::function<bool(ObservedScenarioHealth *, std::wstring *)>
        readScenarioHealth;
    std::function<bool(const std::wstring &, ObservedProfileProbe *,
                       std::wstring *)> readProfileProbe;
    std::function<bool(const std::wstring &, std::wstring *)>
        readSwitchDiagnostics;
    std::function<bool(const std::vector<OutputCondition> &,
                       std::vector<double> *, std::wstring *)>
        readCurrentOutputValues;
    std::function<bool()> localLightingIsAvailable;
    std::function<bool(const std::wstring &, bool *, std::wstring *)>
        readSwitchVisible;
    std::function<bool(std::uint64_t, std::vector<ObservedOutputChange> *,
                       std::wstring *)> readOutputChangesAfter;
    std::function<bool(std::vector<SwitchIdentity> *, std::wstring *)> readSwitchInventory;
};

class Runner {
public:
    explicit Runner(RunnerOperations operations = {});
    ~Runner();

    Runner(const Runner &) = delete;
    Runner &operator=(const Runner &) = delete;

    bool start(const Action &action, std::uint64_t nowMilliseconds,
               std::wstring *error = nullptr);
    bool service(std::uint64_t nowMilliseconds);
    void stop(const std::wstring &status);
    void abandonBecauseSessionChanged();

    bool running() const { return running_; }
    const std::wstring &status() const { return status_; }
    bool takeCheckpointCollectionChanged();

private:
    bool fail(const std::wstring &message);
    bool servicePulseSequence(std::uint64_t nowMilliseconds);
    bool serviceOutputWait(std::uint64_t nowMilliseconds);
    bool readOutputEvidence(std::uint64_t after,
                            std::vector<ObservedOutputChange> *changes);
    bool serviceDisplayWait(std::uint64_t nowMilliseconds);
    bool serviceEvidenceStep(const Step &step, std::uint64_t nowMilliseconds);
    bool serviceInteractionStep(const Step &step, std::uint64_t nowMilliseconds);
    bool serviceStateStep(const Step &step, std::uint64_t nowMilliseconds);
    bool serviceControlStep(const Step &step, std::uint64_t nowMilliseconds);
    struct DisplayCycle {
        bool active = false, closed = false;
        int pulses = 0;
        std::uint64_t deadline = 0, sequence = 0;
        std::wstring previous;
    } cycle_;
    bool serviceSwitchTimeline(const Step &step, std::uint64_t nowMilliseconds);
    bool serviceBasicStep(const Step &step, std::uint64_t nowMilliseconds);
    bool outputChangeMatchesPendingExpectation(
        const ObservedOutputChange &change) const;
    bool displayTextSnapshotMatchesPendingExpectation(
        const ObservedDisplayTextSnapshot &snapshot) const;
    bool outputValueMatchesExpectation(
        double value, const std::wstring &expectation) const;
    void replaceCurrentChoiceWithSelectedSwitchPath(
        const std::vector<TimedSwitch> &switches,
        int holdMilliseconds, int settleMilliseconds);
    void releaseEverySwitchOwnedByThisRun();

    RunnerOperations operations_;
    std::vector<Step> steps_;
    std::size_t nextStepIndex_ = 0;
    std::uint64_t nextActionAtMilliseconds_ = 0;
    bool timelineActive_ = false;
    std::size_t timelineIndex_ = 0;
    std::uint64_t timelineStartedMs_ = 0;
    std::map<std::wstring, bool> timelineRestore_;
    bool running_ = false;
    bool preserveSwitchesOnSuccess_ = false;
    bool waiting_ = false;
    bool pulseIsClosed_ = false;
    bool checkpointCollectionChanged_ = false;
    bool outputWaitIsActive_ = false;
    std::uint64_t outputWaitAfterSequence_ = 0;
    std::uint64_t outputWaitDeadlineMilliseconds_ = 0;
    std::wstring outputWaitKind_;
    std::wstring outputWaitIdentity_;
    std::wstring expectedOutputValue_;
    std::map<std::wstring, std::uint64_t> outputBookmarks_;
    bool displayWaitIsActive_ = false;
    std::uint64_t displayWaitAfterSequence_ = 0;
    std::uint64_t displayWaitDeadlineMilliseconds_ = 0;
    std::wstring displayWaitPattern_;
    std::map<std::wstring, std::uint64_t> displayBookmarks_;
    bool diagnosticWaitIsActive_ = false;
    std::uint64_t diagnosticWaitDeadlineMilliseconds_ = 0;
    bool choiceWaitIsActive_ = false;
    std::uint64_t choiceWaitDeadlineMilliseconds_ = 0;
    bool currentOutputWaitIsActive_ = false;
    std::uint64_t currentOutputWaitDeadlineMilliseconds_ = 0;
    bool profileProbeWaitIsActive_ = false;
    std::uint64_t profileProbeWaitDeadlineMilliseconds_ = 0;
    bool pulseSequenceIsActive_ = false;
    bool pulseSequenceSwitchIsClosed_ = false;
    std::wstring pulseSequenceClosedSwitch_;
    bool pulseSequenceBeforeDelayApplied_ = false;
    std::size_t pulseSequenceSwitchIndex_ = 0;
    std::uint64_t pulseSequenceEvidenceCursor_ = 0;
    std::uint64_t pulseSequenceDeadlineMilliseconds_ = 0;
    bool pulseSequenceEvidenceIsArmed_ = false;
    bool pulseSequenceHeldSwitchIsClosed_ = false;
    std::wstring pulsingSwitch_;
    std::set<std::wstring> heldSwitches_;
    std::wstring status_;
};

}  // namespace kiki::native::playtest
