#include "ScenarioCatalogDetail.h"

#include "../runtime/checkpoints/CheckpointName.h"
#include "../../platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;

namespace kiki::native::playtest::detail {

std::wstring fieldString(const Value &value, std::string_view key) {
    const Value *field = value.find(key);
    return field && field->isString() ? wide(field->string()) : std::wstring();
}

int fieldInt(const Value &value, std::string_view key, int fallback,
             int minimum, int maximum) {
    const Value *field = value.find(key);
    std::int64_t parsed = 0;
    return field && field->integer(&parsed)
        ? static_cast<int>(std::clamp<std::int64_t>(parsed, minimum, maximum))
        : fallback;
}

bool sameText(const std::wstring &left, const std::wstring &right) {
    return _wcsicmp(left.c_str(), right.c_str()) == 0;
}

// Premium and Limited Edition use the same game code. Normalize only the
// edition suffix: Pro, other titles, and other releases remain distinct.
std::wstring sharedCodeProfile(std::wstring profile) {
    const auto separator = profile.find(L'/');
    if (separator != std::wstring::npos && separator >= 4 &&
        sameText(profile.substr(separator - 4, 4), L"_PRE"))
        profile.replace(separator - 4, 4, L"_LE");
    return profile;
}

bool matchesProfile(const Scenario &scenario, const std::wstring &profile) {
    return scenario.profiles.empty() || std::any_of(
        scenario.profiles.begin(), scenario.profiles.end(),
        [&](const std::wstring &candidate) {
            return sameText(sharedCodeProfile(candidate), sharedCodeProfile(profile));
        });
}

bool readFile(const std::wstring &path, std::string *bytes) {
    std::ifstream source(fs::path(path), std::ios::binary);
    if (!source) return false;
    bytes->assign(std::istreambuf_iterator<char>(source),
                  std::istreambuf_iterator<char>());
    return source.good() || source.eof();
}

bool parseSteps(const Value *steps, std::vector<Step> *result,
                std::wstring *error) {
    if (!steps || !steps->isArray()) {
        if (error) *error = L"Each playtest action needs a steps array.";
        return false;
    }
    for (const Value &item : steps->array()) {
        if (!item.isObject()) {
            if (error) *error = L"Every playtest step must be a JSON object.";
            return false;
        }
        Step step;
        const Value *wait = item.find("wait_ms");
        const std::wstring pulse = fieldString(item, "pulse");
        const std::wstring tap = fieldString(item, "tap");
        const std::wstring set = fieldString(item, "set");
        const std::wstring checkpointSave =
            fieldString(item, "checkpoint_save");
        const std::wstring checkpointRestore =
            fieldString(item, "checkpoint_restore");
        const std::wstring checkpointLoad =
            fieldString(item, "checkpoint_load");
        const std::wstring checkpointDrop =
            fieldString(item, "checkpoint_drop");
        if (const Value *timeline = item.find("switch_timeline")) {
            step.kind = StepKind::SwitchTimeline;
            if (!timeline->isArray() || timeline->array().empty()) {
                if (error) *error = L"A switch timeline needs at least one transition.";
                return false;
            }
            std::uint64_t previous = 0;
            for (const auto &edge : timeline->array()) {
                const auto id = fieldString(edge, "id");
                const auto *at = edge.find("at_us");
                const auto *closed = edge.find("closed");
                std::int64_t time = -1;
                if (id.empty() || !at || !at->integer(&time) || time < 0 ||
                    time > INT64_C(2147483647000) ||
                    static_cast<std::uint64_t>(time) < previous ||
                    !closed || !closed->isBoolean()) {
                    if (error) *error = L"Timeline transitions need an ID, boolean closed, and ordered nonnegative at_us (up to 24 days).";
                    return false;
                }
                previous = static_cast<std::uint64_t>(time);
                step.switchTimeline.push_back({id, previous, closed->boolean()});
            }
            step.timelineEndUs = previous;
            if (const auto *end = item.find("end_us")) {
                std::int64_t time = -1;
                if (!end->integer(&time) || time < 0 || time > INT64_C(2147483647000) ||
                    static_cast<std::uint64_t>(time) < previous) {
                    if (error) *error = L"Timeline end_us must follow the last transition.";
                    return false;
                }
                step.timelineEndUs = static_cast<std::uint64_t>(time);
            }
        } else if (wait && wait->isNumber()) {
            step.kind = StepKind::Wait;
            step.durationMs = fieldInt(item, "wait_ms", 0, 0, 3600000);
        } else if (!pulse.empty() || !tap.empty()) {
            step.kind = StepKind::Pulse;
            step.manualId = !pulse.empty() ? pulse : tap;
            step.durationMs = fieldInt(item, "hold_ms", 120, 20, 10000);
            step.gapMs = fieldInt(item, "gap_ms", 120, 0, 60000);
        } else if (!set.empty()) {
            const Value *closed = item.find("closed");
            if (!closed || !closed->isBoolean()) {
                if (error) *error = L"A set step needs a boolean closed value.";
                return false;
            }
            step.kind = StepKind::Set;
            step.manualId = set;
            step.closed = closed->boolean();
            step.gapMs = fieldInt(item, "gap_ms", 0, 0, 60000);
        } else if (!checkpointSave.empty()) {
            step.kind = StepKind::CheckpointSave;
            step.checkpointName = checkpointSave;
        } else if (!checkpointRestore.empty() || !checkpointLoad.empty()) {
            step.kind = StepKind::CheckpointRestore;
            step.checkpointName = !checkpointRestore.empty()
                ? checkpointRestore : checkpointLoad;
        } else if (!checkpointDrop.empty()) {
            step.kind = StepKind::CheckpointDrop;
            step.checkpointName = checkpointDrop;
        } else {
            if (error)
                *error = L"A playtest step needs wait_ms, pulse/tap, set, or a checkpoint operation.";
            return false;
        }
        if ((step.kind == StepKind::CheckpointSave ||
             step.kind == StepKind::CheckpointRestore ||
             step.kind == StepKind::CheckpointDrop) &&
            !checkpoint::isValidName(step.checkpointName)) {
            if (error) *error = checkpoint::nameRequirements();
            return false;
        }
        result->push_back(std::move(step));
    }
    return true;
}

bool parseStringArray(const Value *array, std::vector<std::wstring> *result,
                      const wchar_t *message, std::wstring *error) {
    if (!array || !array->isArray()) {
        if (error) *error = message;
        return false;
    }
    for (const Value &value : array->array()) {
        if (!value.isString()) {
            if (error) *error = message;
            return false;
        }
        result->push_back(wide(value.string()));
    }
    return true;
}

bool parseGuardCondition(const Value &condition, Step *step) {
    step->conditionType = fieldString(condition, "type");
    if (step->conditionType == L"runtime_state")
        return fieldString(condition, "state") == L"RUNNING";
    if (step->conditionType == L"device_count") {
        const auto *index = condition.find("index"), *count = condition.find("count");
        std::int64_t device = -1, balls = -1;
        if (!index || !count || !index->integer(&device) || !count->integer(&balls) ||
            device < 0 || device > UINT32_MAX || balls < 0 || balls > UINT32_MAX) return false;
        step->deviceIndex = static_cast<std::uint32_t>(device);
        step->expectedDeviceCount = static_cast<std::uint32_t>(balls);
        return true;
    }
    if (step->conditionType == L"display_text") {
        step->displayPattern = fieldString(condition, "pattern");
        return !step->displayPattern.empty();
    }
    if (step->conditionType == L"output") {
        step->outputConditions.push_back({fieldString(condition, "kind"),
            fieldString(condition, "id"), fieldString(condition, "value")});
        return !step->outputConditions.back().expectedValue.empty();
    }
    if (step->conditionType == L"output_rgb") {
        const auto *ids = condition.find("ids"), *color = condition.find("color");
        if (!ids || !ids->isArray() || ids->array().size() != 3 ||
            !color || !color->isArray() || color->array().size() != 3) return false;
        for (int i = 0; i < 3; ++i) {
            std::int64_t channel = -1;
            if (!ids->array()[i].isString() || !color->array()[i].integer(&channel) ||
                channel < 0 || channel > 255) return false;
            step->rgb.push_back(static_cast<int>(channel));
            step->outputConditions.push_back({fieldString(condition, "kind"),
                wide(ids->array()[i].string()), L"*"});
        }
        step->minBrightness = fieldInt(condition, "min_brightness", 16, 1, 255);
        return true;
    }
    return false;
}

bool parseManifestEvents(const Value *events, std::vector<Command> *commands,
                         std::wstring *error) {
    if (!events || !events->isArray()) {
        if (error) *error = L"Every manifest action needs an events array.";
        return false;
    }
    for (std::size_t eventIndex = 0; eventIndex < events->array().size(); ++eventIndex) {
        const Value &value = events->array()[eventIndex];
        if (!value.isObject()) {
            if (error) *error = L"Every manifest event must be an object.";
            return false;
        }
        const Value *argv = value.find("argv");
        if (const auto *control = value.find("control")) {
            if (error) *error = L"Invalid scenario guard or condition.";
            std::int64_t skip = -1;
            const auto *count = control->find("skip_events");
            if (fieldString(*control, "kind") != L"guard" || !count ||
                !count->integer(&skip) || skip < 0 ||
                static_cast<std::uint64_t>(skip) > events->array().size() - eventIndex - 1)
                return false;
            bool found = false;
            for (const auto *mode : {"skip_when", "skip_unless", "require"}) {
                const auto *condition = control->find(mode);
                if (!condition) continue;
                Command guard;
                guard.eventIndex = eventIndex;
                guard.control.emplace();
                guard.control->kind = StepKind::Guard;
                guard.control->guardMode = wide(mode);
                guard.control->skipToEvent = eventIndex + 1 + static_cast<std::size_t>(skip);
                if (!parseGuardCondition(*condition, &*guard.control)) return false;
                commands->push_back(std::move(guard));
                found = true;
            }
            if (!found) return false;
        }
        if (!argv) continue;  // A note-only compiled event is intentional.
        Command command;
        command.eventIndex = eventIndex;
        if (!parseStringArray(argv, &command.argv,
                              L"Manifest argv must be an array of strings.",
                              error) || command.argv.empty())
            return false;
        command.note = fieldString(value, "note");
        command.hint = fieldString(value, "hint");
        command.source = fieldString(value, "source");
        if (const Value *path = value.find("brick_path"))
            if (!parseStringArray(
                    path, &command.brickPath,
                    L"Manifest brick_path must be an array of strings.", error))
                return false;
        if (const Value *retain = value.find("retain_on_failure"))
            command.retainOnFailure = retain->isBoolean() && retain->boolean();
        if (const Value *preserve =
                value.find("preserve_bookmarks_on_failure"))
            command.preserveBookmarksOnFailure =
                preserve->isBoolean() && preserve->boolean();
        commands->push_back(std::move(command));
        if (const auto *condition = value.find("stop_when")) {
            if (error) *error = L"Invalid bounded loop stop condition.";
            const auto *loop = value.find("loop");
            if (!loop || fieldString(*loop, "id").empty()) return false;
            std::size_t end = eventIndex + 1;
            while (end < events->array().size()) {
                const auto *next = events->array()[end].find("loop");
                if (!next || fieldString(*next, "id") != fieldString(*loop, "id")) break;
                ++end;
            }
            Command guard;
            guard.eventIndex = eventIndex;
            guard.control.emplace();
            guard.control->kind = StepKind::Guard;
            guard.control->guardMode = L"skip_when";
            guard.control->requireLoopMatch = fieldInt(*loop, "iteration", 0, 0, 100000) ==
                fieldInt(*loop, "repeat", -1, 0, 100000);
            guard.control->skipToEvent = end;
            if (!parseGuardCondition(*condition, &*guard.control)) return false;
            commands->push_back(std::move(guard));
        }
    }
    return true;
}

}  // namespace kiki::native::playtest::detail
