#pragma once

#include "modules/launchpad/notes/NotificationPolicy.h"

#include "modules/launchpad/dashboard/GamePresentation.h"
#include "modules/launchpad/controls/InputBinding.h"
#include "modules/vpx/companion_files/CompanionFiles.h"
#include "../../../platform/windows/PortableEnvironment.h"
#include "../inspection/RootInspection.h"

#include <algorithm>
#include <atomic>
#include <cwctype>
#include <filesystem>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::workbench {

enum class RuntimeToggle {
    FactoryConfigInvalid,
    QrReaderDisconnected,
    InsiderConnected,
    Topper,
    Spike2Serialized,
    Spike2DirectVideo,
};

struct RuntimeOverrides {
    /* -1 inherits the global/default value, 0 forces off, and 1 forces on. */
    int factoryConfigInvalid = -1;
    int qrReaderDisconnected = -1;
    int insiderConnected = -1;
    int topper = -1;
    int spike2Serialized = -1;
    int spike2DirectVideo = -1;
};

struct RomPreferences {
    RuntimeOverrides runtimeOverrides;
    /* What VPX's Topper window shows for this game: "" picks automatically
     * (an installed topper video, else the live-LED topper artwork when the
     * game has one and the topper toggle is effective), "video", "image", "led", or
     * "off" to suppress the Kiki topper for the session. A source choice,
     * not a toggle, so it lives beside the other string choices. */
    std::wstring topperSource;
    std::optional<bool> showStartupMessages;
};

struct GameSelection {
    std::wstring identity;
    std::wstring tableFile;
    std::wstring romRoot;
    RomPreferences stock;
    std::map<std::wstring, RomPreferences> editions;
    // Resolved from the selected ROM, including an implicit single choice.
    std::wstring activeEdition;
    RomPreferences &runtime() {
        return activeEdition.empty() ? stock : editions[activeEdition];
    }
    const RomPreferences &runtime() const {
        if (activeEdition.empty()) return stock;
        const auto it = editions.find(activeEdition);
        static const RomPreferences defaults;
        return it == editions.end() ? defaults : it->second;
    }
    /* A manual integration choice binds to one table file and outranks every
     * automatic detection: "kiki", "vpx" (detect ROM needs), "pinmame"
     * (a manually named VPinMAME set), "vpmu" (VPX with VPMU), "scripted" (no ROM), or ""
     * (automatic). integrationOverrideFile records which table file was
     * selected when the choice was made. */
    std::wstring integrationOverrideFile, integrationOverride;
    /* The last automatic script inspection of detectedFile, kept so the
     * table type is set at logical points (adding a game, choosing a table
     * file, Detect automatically) instead of re-reading table scripts on
     * every refresh and every start. detectedIntegration is "kiki", "vpmu", "vpx"
     * or "unknown"; detectedRomRequirement is "none", "required" or
     * "unknown"; detectedRomName is the parsed PinMAME set;
     * detectedRomCandidates is the comma-joined literal game names the
     * script offers when the single set could not be resolved. */
    // Detector revision invalidates older cached classifications once.
    std::wstring detectedFile, detectedIntegration, detectedIntegrationRevision;
    std::wstring detectedRomRequirement, detectedRomName;
    std::wstring detectedRomCandidates;
    /* The VPinMAME set chosen for the "pinmame" override. */
    std::wstring pinMameRomName;
    // Selected file plus the declined candidate and its modification time.
    std::wstring ignoredNewerTable;
    bool manualTableSelection = false;
    // Preserve old per-game keys across reordering for previous Gadget versions.
    // These values never enter a launch.
    std::wstring legacyCpuBackend;
    // Bind profile-keyed choices to their card even for externally stored games.
    std::wstring libraryDirectory;
};

struct Settings {
    std::wstring machineSetupStatus; // empty, deferred, or complete
    std::wstring machineType; // Empty: not established; desktop or cabinet.
    bool automaticTableDefaults = true; // Only when creating a missing INI.
    notifications::Preferences notifications;
    std::wstring libraryRoot;
    std::wstring tablesRoot;
    std::wstring updateFeed;
    bool updateNotifications = true;
    bool showInstallationInfo = false;
    std::wstring publisherKeyOverride;
    std::wstring vpxExecutable;
    std::wstring vpmuExecutable; // Optional VPX player for VPMU tables only.
    std::vector<std::wstring> tableDirectories;
    std::vector<GameSelection> gameSelections;
    std::vector<kiki::launchpad::dashboard::ItemPreference>
        dashboardPreferences;
    std::wstring romPresentation = L"resizable";
    int romWidth = 1280;
    int romHeight = 720;
    std::wstring runtimeOptions;
    bool insiderConnectedEnabled = false;
    bool topperEnabled = false;
    /* Launch tables through the VPX editor ("-edit") instead of straight
     * into play ("-play"): table authors need the editor route because a
     * "-play" session never offers the D debug window or the Live Editor. */
    bool vpxEditorLaunch = false;
    bool protectEditorRomSaves = false;
    bool rememberRomPlacement = true;
    bool toolkitAlwaysOnTop = true;
    bool showFps = true;
    bool autoOpenToolkit = true;
    bool toolkitCollapsed = false;
    std::wstring switchView = L"list";
    std::wstring launchpadPalette = L"purple";
    int galleryCardSize = 0; // Logical pixels, 0 fits the entire library.
    std::string viewerPlayerUuid;
    /* System-wide key that logs in the active Insider Connected player
     * while a ROM runs: one character, F1-F24, or "none". */
    std::wstring loginHotkey = L"6";
    // Player 1's keyboard value retains login_hotkey for older installations.
    std::array<bindings::Assignment, bindings::kActionCount> inputBindings = [] {
        std::array<bindings::Assignment, bindings::kActionCount> result{};
        for (size_t i = 0; i < result.size(); ++i) result[i].display = display_action::defaultForBinding(i);
        return result;
    }();
    /* A serial (RS-232 or USB-CDC) barcode reader that logs a player in
     * from their QR. Empty disables it. Reading the scanner on its own
     * port keeps its characters out of the table that has focus. */
    std::wstring loginScannerPort;
    unsigned loginScannerBaud = 9600;
    // "", "tray", or "taskbar"; empty means ask the first time.
    std::wstring minimizePreference;
    bool closeToTray = false;
    std::wstring displayToggleMonitor;
    // Empty means prompt; "always" switches automatically, "never" disables checks.
    std::wstring newerTablePreference;
    std::wstring tableFilenamePreference = L"never"; // Opt-in: ask, always, never.
    // V2 intentionally has no fallback to the old copy/move preferences: users
    // review the newly available folder-sharing choice at the next relevant action.
    std::wstring companionFileMode;
    std::vector<companion_files::FolderPreference> companionFolderPreferences;
    std::wstring companionOverridePolicy; // ask, shared, individual; independent of file naming.
    std::vector<std::wstring> acknowledgedCompanionOverrides;
    /* The Gadget checkout that owns tools/layout_editor.py and the playfield
     * bundles it edits. Empty until a developer names it; a Gadget without it
     * simply asks the first time and never infers a sibling checkout. */
    std::wstring layoutEditorGadgetRoot;
};

inline int runtimeOverride(const RuntimeOverrides &overrides,
                           RuntimeToggle option) {
    switch (option) {
        case RuntimeToggle::FactoryConfigInvalid:
            return overrides.factoryConfigInvalid;
        case RuntimeToggle::QrReaderDisconnected:
            return overrides.qrReaderDisconnected;
        case RuntimeToggle::InsiderConnected:
            return overrides.insiderConnected;
        case RuntimeToggle::Topper:
            return overrides.topper;
        case RuntimeToggle::Spike2Serialized:
            return overrides.spike2Serialized;
        case RuntimeToggle::Spike2DirectVideo:
            return overrides.spike2DirectVideo;
    }
    return -1;
}

inline void setRuntimeOverride(RuntimeOverrides *overrides,
                               RuntimeToggle option, int value) {
    if (!overrides) return;
    value = value < 0 ? -1 : value > 0 ? 1 : 0;
    switch (option) {
        case RuntimeToggle::FactoryConfigInvalid:
            overrides->factoryConfigInvalid = value;
            break;
        case RuntimeToggle::QrReaderDisconnected:
            overrides->qrReaderDisconnected = value;
            break;
        case RuntimeToggle::InsiderConnected:
            overrides->insiderConnected = value;
            break;
        case RuntimeToggle::Topper:
            overrides->topper = value;
            break;
        case RuntimeToggle::Spike2Serialized:
            overrides->spike2Serialized = value;
            break;
        case RuntimeToggle::Spike2DirectVideo:
            overrides->spike2DirectVideo = value;
            break;
    }
}

inline std::wstring directoryKey(const std::wstring &directory) {
    auto path = std::filesystem::path(directory).lexically_normal();
    if (!path.has_filename()) path = path.parent_path();
    auto key = path.wstring();
    std::transform(key.begin(), key.end(), key.begin(),
                   [](wchar_t ch) { return std::towlower(ch); });
    return key;
}

struct GameSelectionIdentity {
    std::wstring name, directory;
};

// The registered directory owns the choice. Old settings have only paths
// and an identity. Never resolve an ambiguous identity by vector order.
template<class S>
auto findGameSelection(S &settings, const std::wstring &identity,
                       const std::wstring &directory = {}) -> decltype(settings.gameSelections.data()) {
    using Pointer = decltype(settings.gameSelections.data());
    Pointer named = nullptr, byPath = nullptr;
    bool duplicateName = false, duplicatePath = false;
    if (!directory.empty()) {
        for (auto &choice : settings.gameSelections)
            if (_wcsicmp(choice.libraryDirectory.c_str(), directory.c_str()) == 0) return &choice;
    }
    const auto key = directoryKey(directory);
    for (auto &choice : settings.gameSelections) {
        const bool sameName = _wcsicmp(choice.identity.c_str(), identity.c_str()) == 0;
        if (sameName) {
            if (named) duplicateName = true;
            named = &choice;
        }
        if (key.empty()) continue;
        if (!choice.libraryDirectory.empty()) {
            if (sameName && directoryKey(choice.libraryDirectory) == key) return &choice;
            continue;
        }
        if (!sameName && choice.identity.find(L'/') == std::wstring::npos) continue;
        const auto root = directoryKey(choice.romRoot);
        if (directoryKey(std::filesystem::path(choice.tableFile).parent_path().wstring()) == key ||
            root == key || root.rfind(key + L"\\", 0) == 0) {
            if (byPath) duplicatePath = true;
            byPath = &choice;
        }
    }
    if (byPath) return duplicatePath ? nullptr : byPath;
    if (duplicateName || !named) return nullptr;
    if (key.empty()) return named;
    if (!named->libraryDirectory.empty()) return nullptr;
    const auto leaf = std::filesystem::path(key).filename();
    for (const auto &other : settings.tableDirectories) {
        const auto candidate = directoryKey(other);
        if (candidate != key && std::filesystem::path(candidate).filename() == leaf) return nullptr;
    }
    return named;
}

template<class S>
auto findGameSelection(S &settings, const GameSelectionIdentity &game) {
    return findGameSelection(settings, game.name, game.directory);
}

inline bool gameShowsStartupMessages(const GameSelection *selection,
                                     std::string_view platform = {}) {
    constexpr bool defaultVisible = true;
    (void)platform;
    return selection ? selection->runtime().showStartupMessages.value_or(defaultVisible) : defaultVisible;
}

inline bool globalRuntimeToggle(const Settings &settings,
                                RuntimeToggle option) {
    switch (option) {
        case RuntimeToggle::InsiderConnected:
            return settings.insiderConnectedEnabled;
        case RuntimeToggle::Topper:
            return settings.topperEnabled;
        case RuntimeToggle::FactoryConfigInvalid:
        case RuntimeToggle::QrReaderDisconnected:
        case RuntimeToggle::Spike2Serialized:
        case RuntimeToggle::Spike2DirectVideo:
            return false;
    }
    return false;
}

/* One discovered library game, reduced to what folder-sync repair needs: the
 * selection identity it binds to and the table files and extracted ROM
 * roots found under its current folder. */
struct DiscoveredGamePaths {
    std::wstring identity;
    std::vector<std::wstring> tableFiles;
    std::vector<std::wstring> extractedRomRoots;
    std::wstring profileId;
};

// A manual controller choice belongs to one table file, not every version
// grouped under the same game. Does not mutate the saved choice.
inline constexpr bool knownIntegrationOverride(std::wstring_view value) {
    return value == L"kiki" || value == L"vpx" || value == L"pinmame" || value == L"vpmu" || value == L"scripted";
}

std::wstring integrationOverrideForTable(const GameSelection *selection,
                                        const std::wstring &table);
// Preview repairs on a copy for "Sync table folders once". Only a single
// inspected root matching the saved game and release may replace a missing
// ROM. Table file relocation is limited to a folder sync that changes folders.
std::vector<std::wstring> repairGameSelectionPaths(
    Settings *settings, const std::vector<DiscoveredGamePaths> &games,
    bool repairTableFiles = true, const std::atomic_bool *cancel = nullptr);

/* Forgets a game's saved selection (table file, ROM root, and per-game
 * options) so removing it from the library genuinely resets it. */

struct WindowPlacement {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;
    bool valid = false;
    bool maximized = false;
    bool alwaysOnTop = false;
    bool pinPreferenceExplicit = false;
};

bool loadSettings(const PortablePaths &paths, Settings *settings,
                  std::wstring *error = nullptr);
bool saveSettings(const PortablePaths &paths, const Settings &settings,
                  std::wstring *error = nullptr);
bool saveRomPresentation(const PortablePaths &paths, const Settings &settings,
                         std::wstring *error = nullptr);
bool addTableDirectory(Settings *settings, const std::wstring &directory);
bool removeTableDirectory(Settings *settings, const std::wstring &directory);
bool loadWindowPlacement(const PortablePaths &paths,
                         std::wstring_view gameScope,
                         std::wstring_view windowName,
                         WindowPlacement *placement,
                         std::wstring *error = nullptr);
unsigned loadWindowRotation(const PortablePaths &paths, std::wstring_view scope,
                            std::wstring_view name, unsigned fallback);
bool saveWindowRotation(const PortablePaths &paths, std::wstring_view scope,
                        std::wstring_view name, unsigned degrees,
                        std::wstring *error = nullptr);
bool saveWindowPlacement(const PortablePaths &paths,
                         std::wstring_view gameScope,
                         std::wstring_view windowName,
                         const WindowPlacement &placement,
                         std::wstring *error = nullptr);

struct CatalogEntry {
    std::wstring title;
    std::wstring edition;
    std::wstring version;
};

struct Catalog {
    std::wstring sourceUrl;
    std::wstring retrievedUtc;
    std::vector<CatalogEntry> entries;
};

bool parseSternCatalog(std::string_view html, Catalog *catalog,
                       std::wstring *error = nullptr);
bool saveCatalogCache(const std::wstring &path, const Catalog &catalog,
                      std::wstring *error = nullptr);
bool loadCatalogCache(const std::wstring &path, Catalog *catalog,
                      std::wstring *error = nullptr);
const CatalogEntry *findCatalogEntry(const Catalog &catalog,
                                     std::wstring_view gameId);
bool catalogIsStale(const Catalog &catalog, std::uint64_t maximumAgeHours = 168);

struct Snapshot {
    std::wstring source;
    std::wstring operation;
    std::wstring directory;
    std::wstring storedFile;
    std::wstring manifest;
    std::string originalSha256;
};

bool snapshotFile(const PortablePaths &paths, const std::wstring &source,
                  const std::wstring &operation, Snapshot *snapshot,
                  std::wstring *error = nullptr);
bool restoreSnapshot(const Snapshot &snapshot, const std::wstring &destination,
                     std::wstring *error = nullptr);
bool repairTableSidecar(const std::wstring &sidecar,
                        std::wstring *error = nullptr, const std::wstring &vpxExecutable = {});

bool validateVpxPackage(const std::wstring &package,
                        std::uint64_t expectedBytes,
                        std::wstring *error = nullptr);
bool publishVpxPackage(const std::wstring &package,
                       std::uint64_t expectedBytes,
                       const std::wstring &tablesRoot,
                       const std::wstring &tableFolder,
                       const std::wstring &fileName,
                       std::wstring *installedFile,
                       std::wstring *error = nullptr);

struct WorkspacePlan {
    bool ready = false;
    bool alreadyExists = false;
    std::wstring tableDirectory;
    std::wstring tableFile;
    std::wstring blankTableSource;
    std::wstring tableIni;
    std::wstring projectFile;
    std::wstring readmeFile;
    std::wstring imageLink;
    std::wstring stateDirectory;
    std::wstring displayName;
    std::wstring installationId;
    std::wstring profileId;
    std::wstring gameRoot;
    std::vector<std::wstring> changes;
    std::vector<std::wstring> blockers;
};

WorkspacePlan planWorkspace(const inspect::RootReport &root,
                            const std::wstring &tablesRoot,
                            const std::wstring &displayNameOverride,
                            const std::wstring &blankTableSource);
bool createWorkspace(const PortablePaths &paths, const WorkspacePlan &plan,
                     std::wstring *error = nullptr);

}  // namespace kiki::native::workbench
