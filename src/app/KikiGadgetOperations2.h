#pragma once

#include "KikiGadgetState.h"

namespace kiki::native::stern { struct ManualLink; struct Release; }
namespace kiki::native::download_source { enum class Source; }
namespace kiki::native::game_notes { struct Note; }

namespace kiki::gadget_app {
void requestSternBadges(AppState *state, const std::string &family, const std::wstring &title);
void requestSternAvatars(AppState *state, HWND owner, std::function<void()> refresh);
// Writes "[startup] <stage> at N ms" (from process creation) to the log.
void logStartupStage(AppState *state, const wchar_t *stage);
void refreshArtworkInstalledState(AppState *state);
void requestDndTopperArtwork(AppState *state, bool background);
void requestVenomTopperArtwork(AppState *state);
void downloadEnabledTopperArtwork(AppState *state, const kiki::native::TableEntry *only = nullptr);
void finishArtwork(AppState *state, std::unique_ptr<ArtworkWorkResult> result);

std::wstring dashboardDisplayName(const AppState *state, size_t index);
std::wstring selectedDashboardDisplayName(const AppState *state);
// The selected game's applied linked-table availability; empty while pending.
const kiki::table_actions::Availability *selectedTableAvailability(
    const AppState *state, const kiki::native::TableEntry *table);
// Requests availability for the selected table when it changed, or always when forced.
void refreshSelectedTableAvailability(AppState *state, bool force = false);
void finishSelectedTableAvailability(AppState *state);
bool selectedGameReady(const AppState *state);
bool selectedRomReady(const AppState *state);
bool selectedVpxReady(const AppState *state);
std::wstring lowercase(std::wstring value);
native::workbench::GameSelectionIdentity gameSelectionIdentity(const native::TableEntry &table);
kiki::native::workbench::GameSelection *gameSelection(
    AppState *state, const kiki::native::TableEntry &table, bool create);
bool explainAndRejectMismatchedRom(
    AppState *state, const kiki::native::TableEntry &table,
    const kiki::native::inspect::RootReport &root);
std::wstring selectedTableFile(AppState *state,
                               const kiki::native::TableEntry &table);
std::wstring selectedRomRoot(AppState *state,
                             const kiki::native::TableEntry &table);
// The ROM line the selected-game card and the top-left details share: a
// Kiki root, a PinMAME set that is found or missing, or word that the table
// needs none. `fullPath` names the whole path; otherwise only its last part.
struct RomDetail {
    std::wstring text;
    bool missing = false;
};
RomDetail romDetail(AppState *state, const kiki::native::TableEntry *table,
                    bool fullPath);
// The Identity report of an extracted root, inspected at most once per
// refresh (state->inspectedRoots). The reference stays valid until
// forgetInspectedRoots runs. For an empty path it returns an empty report.
const kiki::native::inspect::RootReport &inspectRootForListing(
    AppState *state, const std::wstring &rootPath);
// Drops the memoised reports; call whenever a root may have changed on disk
// or a table's root selection changed.
void forgetInspectedRoots(AppState *state);
const kiki::table_actions::Availability *cardLink(
    const AppState *state, const kiki::native::TableEntry &table);
const std::vector<InstalledRom> &installedRoms(AppState *state);
std::wstring selectedTableProfileId(
    AppState *state, const kiki::native::TableEntry &table);
std::wstring selectedVpxStatePath(AppState *state, const native::TableEntry &table);
LaunchSettings selectedVpxRom(AppState *state, const native::TableEntry &table);
enum class GameStateUse { Browse, Prepare, ReviewSaves };
std::wstring synchronizeSelectedGameState(AppState *state, GameStateUse use = GameStateUse::Browse);
bool settingsFromRoot(const kiki::native::inspect::RootReport &root,
                      const kiki::native::TableEntry &table,
                      const PortablePaths &paths,
                      LaunchSettings *settings, const std::wstring &runtimePath);
bool offerTableSidecar(AppState *state, const std::wstring &tableFile,
                       const std::wstring &romRoot = {});
bool chooseTableFileForSelected(AppState *state);
bool selectGameTableFile(AppState *state, const kiki::native::TableEntry &table,
                         const std::wstring &path, bool manual, bool alwaysSwitch = false, bool normalize = true);
void checkForNewerTable(AppState *state, bool explicitRefresh = false);
void refreshSelectedGameTables(AppState *state);
void finishSelectedGameTableRefresh(AppState *state);
bool libraryInventoryCanChange(AppState *state);
void restoreAutomaticTableSelection(AppState *state);
bool chooseRomRootForTable(AppState *state,
                           const kiki::native::TableEntry &table);
bool chooseRomRootForSelected(AppState *state);
void offerImportedRomVersion(AppState *state, const std::wstring &tableDirectory,
                             const kiki::native::inspect::RootReport &root,
                             const std::wstring &launchTable = {});
void finishImportedRomSelection(AppState *state, const TableScriptResult &result);
bool samePath(const std::wstring &left, const std::wstring &right);
bool registerTableDirectory(AppState *state, const std::wstring &directory);
void beginTableFolderSync(AppState *state);
void finishTableFolderSync(AppState *state);
bool selectTableDirectory(AppState *state, const std::wstring &directory);
void refreshTableReadiness(AppState *state);
void refreshSelectedTableReadiness(AppState *state);
bool confirmVpxExecutableUsable(AppState *state,
                                const std::wstring &executable);
std::wstring findVpxExecutable(AppState *state);
std::wstring discoverVpxExecutableForGuidedSetup(AppState *state);
bool vpxSupportReady(const std::wstring &executable);
void adoptInstalledVpxRuntime(AppState *state,
                              const std::wstring &executable);
void vpxSetupStatus(const VpxSetupContext &context,
                    const std::wstring &message);
bool ensureSelectedTableConfiguration(AppState *state, bool notify);
void setVpxSetupUi(AppState *state, bool running);
void finishVpxSetup(AppState *state,
                    std::unique_ptr<VpxSetupResult> result, std::wstring *checklistIssue = nullptr);
void installVpxSupport(AppState *state, bool guided = false, const std::wstring &localZip = {},
                       const std::wstring &approvedNewInstall = {});
// The support an edition installs from its own package (app/EditionUpdate.h),
// through the same completion as the public package. False when the edition
// has none, so the caller installs the public package.
bool installEditionSupport(AppState *state, const std::wstring &executable, bool guided, bool repair,
                           bool offerRepairIfCurrent, bool confirmed = false);
void updateLatestVpxPackage(AppState *state, bool repair = false, bool offerRepairIfCurrent = true);
void updateVisualPinball(AppState *state, bool guided = false,
                         bool newInstallation = false, const std::wstring &chosenExecutable = {});
void offerRuntimeInstallationRecovery(AppState *state,
                                      const std::wstring &detail);
bool ensureTablesDirectorySelected(AppState *state);
void runGuidedSetup(AppState *state);
void continueGuidedSetupWithCurrentVpx(AppState *state);
void cancelPendingAddGame(AppState *state);
void continuePendingAddGame(AppState *state);
void showSetupTroubleshootingMenu(AppState *state);
void refreshDebugLogsControl(AppState *state,
                             const kiki::native::TableEntry *table);
void toggleDebugLogs(AppState *state);
void showLogsMenu(AppState *state);
void refreshSimpleSelection(AppState *state);
void refreshVpxStatus(AppState *state);
void refreshSimpleTables(AppState *state, std::function<void()> afterRefresh = {},
                         std::wstring changedDirectory = {}, bool rediscover = false);
void finishLibraryRefresh(AppState *state);
bool selectRuntimeForSimpleTable(AppState *state,
                                 const kiki::native::TableEntry &table);
void saveSimpleRomOptions(AppState *state);
void runSelectedRomForTinkering(AppState *state, ULONGLONG requestedAt = GetTickCount64());
void setupSelectedRom(AppState *state);
void setupSelectedGame(AppState *state, const std::wstring &launchTable = {});
void resumeTableLaunch(AppState *state, const std::wstring &launchTable, const std::wstring &romRoot);
void finishManagedVpxSession(AppState *state);
void launchSelectedTable(AppState *state);
void refreshGameRoots(AppState *state);
void refreshRuntimeReadiness(AppState *state);

// Display commands from the setup menu (DisplayCommands.cpp).
void rotatePlayfieldDisplay(AppState *state, HWND owner = nullptr);
void changeDisplayScaling(AppState *state, HWND owner = nullptr);
void runDisplayBinding(AppState *state, size_t index, HWND owner = nullptr);
void configureDisplayBinding(AppState *state, size_t index, HWND owner = nullptr);

// Per-game resources on the selected card (GameResources.cpp,
// BackglassCommands.cpp).

/* Who the selected game is, in Stern's terms. Built from the most reliable
 * source available: the game's profile id (through the SD catalog, which
 * knows every profiled game's title and edition), then the extracted root's
 * identity, then the release catalog's reading of the folder name. */
struct SelectedGameIdentity {
    std::wstring gameId;   // lowercase Kiki game id, e.g. "foo_fighters_le"
    std::wstring title;    // Stern's title, e.g. "Foo Fighters"
    std::wstring edition;  // "LE", "Pre", "Pro" or empty
    int year = 0;
    bool known() const { return !title.empty(); }
};
SelectedGameIdentity selectedGameIdentity(AppState *state, bool cachedOnly = false);
/* Opens the game's folder, or the nearest one that exists: the table's
 * folder, the table root above the ROM, or the ROM root itself. */
void openSelectedGameFolder(AppState *state);
const kiki::native::stern::Release *selectedGameRelease(AppState *state);
const kiki::native::stern::ManualLink *selectedGameManual(AppState *state);
/* The game note for a game id or profile id that still applies on this
 * machine; a one-time requirement already met (installed artwork) is not
 * repeated. */
const kiki::native::game_notes::Note *applicableGameNote(
    const AppState *state, std::wstring_view gameIdOrProfileId);
void openSelectedGameManual(AppState *state);
void showDownloadAccountsWindow(AppState *state);
HWND createDownloadAccountsPanel(AppState *state, HWND parent, bool sharedLibrary);
bool closeDownloadAccountsPanel(HWND panel);
void showSelectedGameBackglass(AppState *state);
void refreshSelectedBackglassState(AppState *state);
void showSelectedGameTopper(AppState *state);
void refreshSelectedTopperState(AppState *state);
void activateSelectedKikiTopper(AppState *state);
/* Whether the selected game's bundle carries a live-LED Kiki topper. */
bool selectedKikiLedTopper(AppState *state);
/* Turns on VPX's [Topper] window when it is off, reporting either way. */
void ensureVpxTopperWindowOn(AppState *state);
std::wstring selectedTopperSourceForMenu(AppState *state);
void setSelectedTopperSource(AppState *state, const std::wstring &source);
/* VPinballX.ini for the saved VPX executable: beside a portable install,
 * otherwise the versioned roaming folder. Empty when unresolvable. */
std::wstring vpxSettingsIniPath(AppState *state);
bool prepareCompanionsAfterTableChange(AppState *state,
                                       const std::wstring &previousTable,
                                       const std::wstring &newTable, HWND owner = nullptr,
                                       bool beforeLaunch = false);
bool confirmSharedSettingsBeforeLaunch(AppState *state, const std::wstring &table);
void notifyGameLaunch(AppState *state, const std::wstring &profile);
void changeTableCompanionPreference(AppState *state, HWND owner = nullptr);
kiki::native::companion_files::Mode tableCompanionMode(AppState *state, const std::wstring &table);
struct CompanionChoice {
    kiki::native::companion_files::Mode mode = kiki::native::companion_files::Mode::Leave;
    bool remember = false;
    bool asked = false;
};
CompanionChoice chooseTableCompanionMode(AppState *state, const std::wstring &table,
    const std::vector<std::wstring> &sharedPaths, HWND owner = nullptr, const std::wstring &previous = {});
void rememberTableCompanionChoice(AppState *state, const std::wstring &table, const CompanionChoice &choice, HWND owner = nullptr);


/* The Drive tables window (DriveTablesCommands.cpp): lists the tables the
 * Kiki project keeps on its Google Drive for the selected game and records
 * the one downloaded (or already present) as the game's table, exactly as
 * choosing a table by hand does. */
void showSelectedGameDriveTables(AppState *state);
void showSelectedGameBugs(AppState *state);
void showSelectedTableAuthoring(AppState *state);

// "Download from Stern" in the Add game flow (GameDownloadFlow.cpp): opens
// the download window, which lists the catalog, downloads an image with
// resume, and hands the verified ZIP back to beginArchiveImport.
void beginGameDownload(AppState *state);

}  // namespace kiki::gadget_app
