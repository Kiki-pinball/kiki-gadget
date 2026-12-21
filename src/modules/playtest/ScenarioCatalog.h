#pragma once
#include <optional>

#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace kiki::native::playtest {

enum class StepKind {
    Guard,
    RequireRunning,
    InspectDisplay,
    CycleDisplay,
    Wait,
    SwitchTimeline,
    Pulse,
    Set,
    CheckpointSave,
    CheckpointRestore,
    CheckpointDrop,
    MarkOutput,
    WaitOutput,
    MarkDisplay,
    WaitDisplay,
    WaitDeviceCount,
    WaitStartPhase,
    InspectStartDiagnostics,
    PulseDisplayChoice,
    PulseOutputChoice,
    PulseSequenceWaitOutput,
    PulseSequenceWaitDisplay,
    WaitOutputState,
    ActivateOnOutput,
    HoldPulseSequenceWaitOutput,
    AssertNoDrops,
    WaitProfileProbe,
    InspectOutputs,
    InspectEvents,
    InspectIo,
    InspectSwitchDiagnostics,
    AssertSwitch,
};

struct TimedSwitch {
    std::wstring manualId;
    int beforeMs = 0;
};

struct DisplayPulseChoice {
    std::wstring pattern;
    std::vector<TimedSwitch> switches;
};

struct OutputCondition {
    std::wstring kind;
    std::wstring identity;
    std::wstring expectedValue;
};

struct OutputPulseChoice {
    std::wstring kind;
    std::wstring identity;
    std::wstring expectedValue;
    std::vector<TimedSwitch> switches;
    std::vector<OutputCondition> conditions;
};

struct SwitchTransition {
    std::wstring manualId;
    std::uint64_t atUs = 0;
    bool closed = false;
};

struct Step {
    Step() = default;
    Step(StepKind stepKind, std::wstring switchManualId,
         int switchDurationMilliseconds, int followingGapMilliseconds,
         bool switchIsClosed, std::wstring checkpoint)
        : kind(stepKind), manualId(std::move(switchManualId)),
          durationMs(switchDurationMilliseconds),
          gapMs(followingGapMilliseconds), closed(switchIsClosed),
          checkpointName(std::move(checkpoint)) {}

    StepKind kind = StepKind::Wait;
    std::size_t eventIndex = 0;
    std::size_t skipToEvent = 0;
    std::wstring guardMode;
    bool requireLoopMatch = false;
    bool retainOnFailure = false;
    std::wstring conditionType;
    std::vector<int> rgb;
    int minBrightness = 16;
    std::wstring candidatePattern;
    std::wstring anchorPattern;
    int maxCycleSteps = 0;
    int minCandidates = 1;
    int tailCount = 1;
    std::wstring manualId;
    int durationMs = 0;
    int gapMs = 0;
    bool closed = false;
    std::wstring checkpointName;
    std::wstring outputKind;
    std::wstring outputIdentity;
    std::wstring expectedOutputValue;
    std::wstring outputBookmark;
    int timeoutMs = 0;
    std::wstring displayPattern;
    std::wstring displayBookmark;
    bool includeLatestDisplay = false;
    std::uint32_t deviceIndex = 0;
    std::uint32_t expectedDeviceCount = 0;
    std::uint32_t expectedStartPhase = 0;
    std::vector<DisplayPulseChoice> displayChoices;
    std::vector<OutputPulseChoice> outputChoices;
    int settleMs = 0;
    std::vector<TimedSwitch> sequenceSwitches;
    std::vector<SwitchTransition> switchTimeline;
    std::uint64_t timelineEndUs = 0;
    std::vector<OutputCondition> outputConditions;
    int initialDelayMs = 0;
    int armPulseIndex = 0;
    int holdPulseIndex = 0;
    std::wstring profileProbeTag;
    std::wstring profileProbeExpectation;
    std::vector<std::wstring> inspectionArguments;
};

struct Command {
    std::size_t eventIndex = 0;
    std::optional<Step> control;
    std::vector<std::wstring> argv;
    std::wstring note;
    std::wstring hint;
    std::wstring source;
    std::vector<std::wstring> brickPath;
    bool retainOnFailure = false;
    bool preserveBookmarksOnFailure = false;
};

struct Action {
    bool preserveSwitchesOnSuccess = false;
    bool requiresLocalLighting = false;
    std::vector<std::wstring> requiredCoils;
    std::wstring name;
    std::wstring description;
    std::vector<Step> steps;
    std::vector<Command> commands;
    std::vector<std::wstring> unsupportedCommands;
};

struct Scenario {
    std::wstring id;
    std::wstring name;
    std::wstring description;
    std::vector<std::wstring> profiles;
    std::vector<Action> actions;
    std::wstring source;
    bool builtIn = false;
};

bool parse(std::string_view bytes, const std::wstring &source,
           Scenario *scenario, std::wstring *error = nullptr);
bool parseManifest(std::string_view bytes, std::vector<Scenario> *scenarios,
                   std::wstring *error = nullptr);
bool saveValidatedScenarioAtomically(const std::wstring &path,
                                     std::string_view bytes,
                                     std::wstring *error = nullptr);
enum class CatalogScope { ThisGame, AllGames };
bool isCompatible(const Scenario &scenario, const std::wstring &profileId);
std::vector<Scenario> load(const std::wstring &tableDirectory,
                           const std::wstring &profileId,
                           std::wstring *warning = nullptr,
                           CatalogScope scope = CatalogScope::ThisGame);
std::wstring directory(const std::wstring &tableDirectory);
bool createTemplate(const std::wstring &tableDirectory,
                    const std::wstring &profileId,
                    std::wstring *path,
                    std::wstring *error = nullptr);

}  // namespace kiki::native::playtest
