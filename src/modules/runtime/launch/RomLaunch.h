#pragma once

#include "../../../platform/windows/PortableEnvironment.h"
#include "../../game_library/inspection/RootInspection.h"
#include "../../game_library/workbench/Workbench.h"

#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::rom_launch {

struct RuntimeProfileCatalogEntry {
    std::wstring profileId;
    std::wstring gameVersion;
    std::wstring gameDirectory;
};

struct RuntimeOptionsEnvironment {
    struct SavedValue {
        std::wstring name;
        std::wstring value;
        bool wasSet = false;
    };
    std::vector<SavedValue> savedValues;
};

using RuntimeOption = workbench::RuntimeToggle;

bool extractedRootCanRun(const inspect::RootReport &root);
bool prepareLaunchSettingsFromExtractedRoot(
    const inspect::RootReport &root, const std::wstring &stateDirectory,
    LaunchSettings *settings);
std::wstring resolveCanonicalRuntimeProfileId(
    const std::wstring &requestedProfileId,
    const std::wstring &extractedGameDirectory,
    const std::vector<RuntimeProfileCatalogEntry> &catalog);
bool runtimeOptionEnabled(const std::wstring &text, RuntimeOption option);
std::wstring setRuntimeOption(const std::wstring &text, RuntimeOption option,
                              bool enabled);
std::wstring removeRuntimeOption(const std::wstring &text,
                                 RuntimeOption option);
bool effectiveRuntimeOption(const workbench::Settings &settings,
                            const workbench::GameSelection *game,
                            RuntimeOption option);
std::wstring effectiveRuntimeOptions(
    const workbench::Settings &settings,
    const workbench::GameSelection *game);
std::wstring effectiveVpxRuntimeOptions(
    const workbench::Settings &settings,
    const workbench::GameSelection *game);
/* Filter launch options using the platform reported by root inspection.
 * The runtime
 * refuses to start a Spike 1 title with Insider Connected, a forced-invalid
 * factory config, or a forced-disconnected QR reader, so those are switched
 * off here instead of failing the launch; `dropped` receives what was
 * switched off so the log can say so. Serialized scheduling requires a
 * known Spike 2 platform; an empty or unknown platform keeps other options. */
std::wstring runtimeOptionsForPlatform(
    const std::wstring &text, std::string_view platform,
    std::vector<RuntimeOption> *dropped = nullptr);
const wchar_t *runtimeOptionLabel(RuntimeOption option);
void applyRuntimeOptionsEnvironment(const std::wstring &text,
                                    RuntimeOptionsEnvironment *environment);
void restoreRuntimeOptionsEnvironment(RuntimeOptionsEnvironment *environment);

}  // namespace kiki::native::rom_launch
