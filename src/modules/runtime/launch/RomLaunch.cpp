#include "RomLaunch.h"
#include "modules/game_library/workbench/LegacySettings.h"
#include "../host/LinkedPlatforms.h"
#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <filesystem>
#include <sstream>
#include <utility>

namespace fs = std::filesystem;

namespace kiki::native::rom_launch {
namespace {

std::wstring lowercase(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t character) { return std::towlower(character); });
    return value;
}

bool numericVersionComponents(const std::wstring &version,
                              std::vector<unsigned long long> *components) {
    if (!components || version.empty()) return false;
    components->clear();
    size_t begin = 0;
    while (begin < version.size()) {
        const size_t end = version.find(L'.', begin);
        const size_t length = (end == std::wstring::npos ? version.size() : end) - begin;
        if (!length) return false;
        unsigned long long component = 0;
        for (size_t index = begin; index < begin + length; ++index) {
            if (!std::iswdigit(version[index])) return false;
            component = component * 10 + static_cast<unsigned>(version[index] - L'0');
        }
        components->push_back(component);
        if (end == std::wstring::npos) break;
        begin = end + 1;
    }
    while (components->size() > 1 && components->back() == 0)
        components->pop_back();
    return true;
}

bool versionsIdentifyTheSameRelease(const std::wstring &left,
                                    const std::wstring &right) {
    if (lowercase(left) == lowercase(right)) return true;
    std::vector<unsigned long long> leftComponents;
    std::vector<unsigned long long> rightComponents;
    return numericVersionComponents(left, &leftComponents) &&
           numericVersionComponents(right, &rightComponents) &&
           leftComponents == rightComponents;
}

std::wstring requestedVersion(const std::wstring &profileId) {
    const size_t slash = profileId.find(L'/');
    return slash == std::wstring::npos || slash + 1 >= profileId.size()
               ? std::wstring()
               : profileId.substr(slash + 1);
}

std::wstring trim(std::wstring value) {
    const auto whitespace = [](wchar_t character) {
        return std::iswspace(character) != 0;
    };
    value.erase(value.begin(),
                std::find_if_not(value.begin(), value.end(), whitespace));
    value.erase(std::find_if_not(value.rbegin(), value.rend(), whitespace).base(),
                value.end());
    return value;
}

struct RuntimeOptionNames {
    const wchar_t *canonical;
    const wchar_t *legacy;
    const wchar_t *obsolete = nullptr;
    const wchar_t *obsoleteLegacy = nullptr;
};

RuntimeOptionNames runtimeOptionNames(RuntimeOption option) {
    switch (option) {
        case RuntimeOption::FactoryConfigInvalid:
            return {L"KIKI_RUNTIME_FLAG_FACTORY_CONFIG_INVALID",
                    L"KIKI_RUNTIME_FLAG_SPIKE2_FACTORY_CONFIG_INVALID"};
        case RuntimeOption::QrReaderDisconnected:
            return {L"KIKI_RUNTIME_FLAG_QR_READER_DISCONNECTED",
                    L"KIKI_RUNTIME_FLAG_SPIKE2_QR_READER_DISCONNECTED"};
        case RuntimeOption::InsiderConnected:
            return {L"KIKI_RUNTIME_FLAG_IC_ONLINE",
                    L"KIKI_RUNTIME_FLAG_SPIKE2_IC_ONLINE",
                    L"KIKI_RUNTIME_FLAG_IC_OFFLINE",
                    L"KIKI_RUNTIME_FLAG_SPIKE2_IC_OFFLINE"};
        case RuntimeOption::Topper:
            return {workbench::legacy::kTopperOption,
                    workbench::legacy::legacyOptionName(workbench::legacy::kTopperOption)};
        case RuntimeOption::Spike2Serialized:
            return {L"KIKI_SPIKE2_SERIAL", nullptr};
        case RuntimeOption::Spike2DirectVideo:
            return {L"KIKI_SPIKE2_VIDEO", nullptr};
    }
    return {};
}

bool runtimeOptionSeparator(wchar_t value) {
    return !value || value == L',' || value == L';' ||
           std::iswspace(value) != 0;
}

int runtimeOptionValueState(std::wstring value) {
    value = lowercase(std::move(value));
    if (value.empty() || value == L"1" || value == L"on" ||
        value == L"yes" || value == L"true")
        return 1;
    if (value == L"0" || value == L"off" || value == L"no" ||
        value == L"false")
        return 0;
    return -1;
}

bool runtimeOptionNameMatches(const std::wstring &name,
                              const RuntimeOptionNames &names) {
    return _wcsicmp(name.c_str(), names.canonical) == 0 ||
           (names.legacy && _wcsicmp(name.c_str(), names.legacy) == 0);
}

bool managedRuntimeOptionNameMatches(const std::wstring &name,
                                     const RuntimeOptionNames &names) {
    return runtimeOptionNameMatches(name, names) ||
           (names.obsolete && name == names.obsolete) ||
           (names.obsoleteLegacy && name == names.obsoleteLegacy);
}

void saveAndSetEnvironmentValue(const std::wstring &name,
                                const std::wstring &value,
                                RuntimeOptionsEnvironment *environment) {
    if (!environment || name.empty() || name.find(L'=') != std::wstring::npos)
        return;
    const std::wstring comparableName = lowercase(name);
    const auto existing = std::find_if(
        environment->savedValues.begin(), environment->savedValues.end(),
        [&](const RuntimeOptionsEnvironment::SavedValue &saved) {
            return lowercase(saved.name) == comparableName;
        });
    if (existing == environment->savedValues.end()) {
        RuntimeOptionsEnvironment::SavedValue saved;
        saved.name = name;
        const DWORD required = GetEnvironmentVariableW(name.c_str(), nullptr, 0);
        if (required) {
            std::vector<wchar_t> buffer(required);
            const DWORD copied = GetEnvironmentVariableW(
                name.c_str(), buffer.data(), static_cast<DWORD>(buffer.size()));
            if (copied && copied < buffer.size()) {
                saved.wasSet = true;
                saved.value.assign(buffer.data(), copied);
            }
        }
        environment->savedValues.push_back(std::move(saved));
    }
    // Gadget hosts ROM Test in-process. Keep the CRT environment used by the
    // runtime's getenv() calls synchronized with the Win32 environment that a
    // managed VPX child inherits.
    _wputenv_s(name.c_str(), value.c_str());
    SetEnvironmentVariableW(name.c_str(), value.c_str());
}

}  // namespace

bool runtimeOptionEnabled(const std::wstring &text, RuntimeOption option) {
    const RuntimeOptionNames names = runtimeOptionNames(option);
    bool enabled = option == RuntimeOption::Spike2DirectVideo;
    size_t begin = 0;
    while (begin < text.size()) {
        while (begin < text.size() && runtimeOptionSeparator(text[begin]))
            ++begin;
        size_t end = begin;
        while (end < text.size() && !runtimeOptionSeparator(text[end])) ++end;
        if (begin == end) break;
        const size_t equals = text.find(L'=', begin);
        const size_t nameEnd = equals < end ? equals : end;
        if (runtimeOptionNameMatches(
                text.substr(begin, nameEnd - begin), names)) {
            const auto value = equals < end
                ? text.substr(equals + 1, end - equals - 1) : L"1";
            const int state =
                option == RuntimeOption::Spike2DirectVideo
                ? (value == L"gstreamer" ? 0 : 1) : option == RuntimeOption::Spike2Serialized
                ? (value == L"1" ? 1 : 0) : runtimeOptionValueState(value);
            if (state >= 0) enabled = state != 0;
        }
        begin = end;
    }
    return enabled;
}

std::wstring setRuntimeOption(const std::wstring &text, RuntimeOption option,
                              bool enabled) {
    const RuntimeOptionNames names = runtimeOptionNames(option);
    std::wstring result;
    result.reserve(text.size() + std::wcslen(names.canonical) + 5);
    size_t begin = 0;
    while (begin < text.size()) {
        if (runtimeOptionSeparator(text[begin])) {
            result += text[begin++];
            continue;
        }
        size_t end = begin;
        while (end < text.size() && !runtimeOptionSeparator(text[end])) ++end;
        const size_t equals = text.find(L'=', begin);
        const size_t nameEnd = equals < end ? equals : end;
        if (!managedRuntimeOptionNameMatches(
                text.substr(begin, nameEnd - begin), names))
            result.append(text, begin, end - begin);
        begin = end;
    }
    while (!result.empty() &&
           (result.back() == L'\r' || result.back() == L'\n'))
        result.pop_back();
    if (!result.empty()) result += L"\r\n";
    result += names.canonical;
    result +=
        option == RuntimeOption::Spike2DirectVideo
        ? (enabled ? L"=direct" : L"=gstreamer") : (enabled ? L"=1" : L"=0");
    return result;
}

static std::wstring withoutOption(const std::wstring &text, const RuntimeOptionNames &names) {
    std::wstring result;
    result.reserve(text.size());
    size_t begin = 0;
    while (begin < text.size()) {
        if (runtimeOptionSeparator(text[begin])) {
            result += text[begin++];
            continue;
        }
        size_t end = begin;
        while (end < text.size() && !runtimeOptionSeparator(text[end])) ++end;
        const size_t equals = text.find(L'=', begin);
        const size_t nameEnd = equals < end ? equals : end;
        if (!managedRuntimeOptionNameMatches(
                text.substr(begin, nameEnd - begin), names))
            result.append(text, begin, end - begin);
        begin = end;
    }
    while (!result.empty() && std::iswspace(result.back())) result.pop_back();
    return result;
}

std::wstring removeRuntimeOption(const std::wstring &text, RuntimeOption option) {
    return withoutOption(text, runtimeOptionNames(option));
}

bool effectiveRuntimeOption(const workbench::Settings &settings,
                            const workbench::GameSelection *game,
                            RuntimeOption option) {
    const int overrideValue = game
        ? workbench::runtimeOverride(game->runtime().runtimeOverrides, option) : -1;
    if (overrideValue >= 0) return overrideValue != 0;
    switch (option) {
        case RuntimeOption::Spike2Serialized:
        case RuntimeOption::Spike2DirectVideo:
            return runtimeOptionEnabled(settings.runtimeOptions, option);
        default:
            return workbench::globalRuntimeToggle(settings, option);
    }
}

// Strip unsupported keys only from the launch copy. Preserve the user's settings.
static std::wstring withoutUnsupportedOptions(std::wstring text) {
    return workbench::legacy::withoutOptions(
        text, workbench::legacy::launchStrippedOptions(), true);
}

std::wstring effectiveRuntimeOptions(
    const workbench::Settings &settings,
    const workbench::GameSelection *game) {
    std::wstring result = settings.runtimeOptions;
    for (RuntimeOption option : {
             RuntimeOption::FactoryConfigInvalid,
             RuntimeOption::QrReaderDisconnected,
             RuntimeOption::InsiderConnected,
             RuntimeOption::Topper,
             RuntimeOption::Spike2Serialized, RuntimeOption::Spike2DirectVideo})
        result = setRuntimeOption(
            result, option, effectiveRuntimeOption(settings, game, option));
    return withoutUnsupportedOptions(std::move(result));
}

std::wstring effectiveVpxRuntimeOptions(
    const workbench::Settings &settings,
    const workbench::GameSelection *game) {
    // Keep arbitrary ROM-test options out of VPX. Forward only the managed
    // IC, topper fitment, and per-game scheduling/video choices.
    std::wstring result = setRuntimeOption({}, RuntimeOption::InsiderConnected,
        effectiveRuntimeOption(settings, game, RuntimeOption::InsiderConnected));
    result = setRuntimeOption(result, RuntimeOption::Topper,
        effectiveRuntimeOption(settings, game, RuntimeOption::Topper));
    result = setRuntimeOption(result, RuntimeOption::Spike2DirectVideo,
        effectiveRuntimeOption(settings, game, RuntimeOption::Spike2DirectVideo));
    result = setRuntimeOption(result, RuntimeOption::Spike2Serialized,
        effectiveRuntimeOption(settings, game, RuntimeOption::Spike2Serialized));
    return withoutUnsupportedOptions(std::move(result));
}

std::wstring runtimeOptionsForPlatform(
    const std::wstring &text, std::string_view platform,
    std::vector<RuntimeOption> *dropped) {
    std::wstring result = text;
    result = withoutUnsupportedOptions(std::move(result));
    if (platform != "spike2" &&
        runtimeOptionEnabled(result, RuntimeOption::Spike2DirectVideo))
        result = setRuntimeOption(result, RuntimeOption::Spike2DirectVideo, false);
    if (platform != "spike2" &&
        runtimeOptionEnabled(result, RuntimeOption::Spike2Serialized)) {
        result = setRuntimeOption(result, RuntimeOption::Spike2Serialized, false);
        if (dropped) dropped->push_back(RuntimeOption::Spike2Serialized);
    }
    if (platform != "spike1") return result;
    // Spike 1 has no Insider Connected service, factory-config call sites,
    // or QR reader node, and the runtime fails to start rather than ignore
    // a request for them. The topper is an optional node feature the
    // profile gates itself.
    for (RuntimeOption option : {RuntimeOption::FactoryConfigInvalid,
                                 RuntimeOption::QrReaderDisconnected,
                                 RuntimeOption::InsiderConnected}) {
        if (!runtimeOptionEnabled(result, option)) continue;
        result = setRuntimeOption(result, option, false);
        if (dropped) dropped->push_back(option);
    }
    return result;
}

const wchar_t *runtimeOptionLabel(RuntimeOption option) {
    switch (option) {
        case RuntimeOption::FactoryConfigInvalid:
            return L"Forced-invalid factory config";
        case RuntimeOption::QrReaderDisconnected:
            return L"Forced-disconnected QR reader";
        case RuntimeOption::InsiderConnected: return L"Insider Connected";
        case RuntimeOption::Topper: return L"Topper";
        case RuntimeOption::Spike2Serialized:
            return L"Serialized scheduling (Spike 2 diagnostic)";
        case RuntimeOption::Spike2DirectVideo:
            return L"Direct video (FFmpeg, Spike 2 default)";
    }
    return L"Runtime option";
}

void applyRuntimeOptionsEnvironment(
    const std::wstring &text, RuntimeOptionsEnvironment *environment) {
    if (!environment) return;
    restoreRuntimeOptionsEnvironment(environment);
    if (text.empty()) return;
    saveAndSetEnvironmentValue(L"KIKI_RUNTIME_OPTIONS", text, environment);
    std::wistringstream lines(text);
    std::wstring line;
    while (std::getline(lines, line)) {
        line = trim(std::move(line));
        if (line.empty()) continue;
        const size_t equals = line.find(L'=');
        const std::wstring name = trim(line.substr(0, equals));
        if (lowercase(name) == L"kiki_runtime_options") continue;
        const std::wstring value = equals == std::wstring::npos
            ? L"1" : line.substr(equals + 1);
        saveAndSetEnvironmentValue(name, value, environment);
    }
}

void restoreRuntimeOptionsEnvironment(RuntimeOptionsEnvironment *environment) {
    if (!environment) return;
    for (auto saved = environment->savedValues.rbegin();
         saved != environment->savedValues.rend(); ++saved) {
        _wputenv_s(saved->name.c_str(),
                   saved->wasSet ? saved->value.c_str() : L"");
        SetEnvironmentVariableW(saved->name.c_str(),
                                saved->wasSet ? saved->value.c_str() : nullptr);
    }
    environment->savedValues.clear();
}

bool extractedRootCanRun(const inspect::RootReport &root) {
    if (root.layoutStatus != "complete" || root.identity.gameId.empty() ||
        root.identity.version.empty() || root.runtime.gameBinary.empty())
        return false;
    // A self-contained ROM set is one file: the runtime reads its game
    // member and its root/ in place.
    if (root.kind == "rom_set") return regularFile(root.path);
    const fs::path executable = fs::path(root.path) /
        fs::path(wide(root.runtime.gameBinary));
    return regularFile(executable.wstring());
}

bool prepareLaunchSettingsFromExtractedRoot(
    const inspect::RootReport &root, const std::wstring &stateDirectory,
    LaunchSettings *settings) {
    if (!settings || stateDirectory.empty() || !extractedRootCanRun(root))
        return false;
    std::wstring profile = wide(root.identity.gameId);
    std::transform(profile.begin(), profile.end(), profile.begin(),
                   [](wchar_t character) { return std::towupper(character); });
    std::wstring exactVersion = root.identity.versionSlug.empty()
        ? wide(root.identity.version) : wide(root.identity.versionSlug);
    std::replace(exactVersion.begin(), exactVersion.end(), L'_', L'.');
    settings->gamePath = root.kind == "rom_set"
        ? root.path
        : (fs::path(root.path) / fs::path(wide(root.runtime.gameBinary))).wstring();
    settings->sysrootPath = root.path;
    settings->statePath = stateDirectory;
    settings->profileId = profile + L"/" + exactVersion;
    return true;
}

std::wstring resolveCanonicalRuntimeProfileId(
    const std::wstring &requestedProfileId,
    const std::wstring &extractedGameDirectory,
    const std::vector<RuntimeProfileCatalogEntry> &catalog) {
    for (const RuntimeProfileCatalogEntry &entry : catalog)
        if (lowercase(entry.profileId) == lowercase(requestedProfileId))
            return entry.profileId;

    const std::wstring version = requestedVersion(requestedProfileId);
    if (version.empty() || extractedGameDirectory.empty())
        return requestedProfileId;
    const std::wstring directory = lowercase(extractedGameDirectory);
    const auto requestedGame = lowercase(requestedProfileId.substr(0, requestedProfileId.find(L'/')));
    if (requestedGame.empty()) return requestedProfileId;
    const RuntimeProfileCatalogEntry *match = nullptr;
    for (const RuntimeProfileCatalogEntry &entry : catalog) {
        const auto game = lowercase(entry.profileId.substr(0, entry.profileId.find(L'/')));
        if ((requestedGame != directory && requestedGame != game) ||
            lowercase(entry.gameDirectory) != directory ||
            !versionsIdentifyTheSameRelease(version, entry.gameVersion))
            continue;
        if (match) return requestedProfileId;
        match = &entry;
    }
    return match ? match->profileId : requestedProfileId;
}

}  // namespace kiki::native::rom_launch
