#pragma once

#include "KikiGadgetState.h"

namespace kiki::gadget_app {

std::wstring versionText();
void usePollTimerInterval(AppState *state, UINT milliseconds);
void usePollTimerIntervalAppropriateForVisibleWork(AppState *state);
void removeMainWindowTrayIcon(AppState *state);
bool addMainWindowTrayIcon(AppState *state);
void restoreMainWindowFromTray(AppState *state);
void showMainWindowTrayMenu(AppState *state);
void minimizeMainWindow(AppState *state);
void minimizeMainWindowToTray(AppState *state);
void userCloseMainWindow(AppState *state);
void changeMinimizePreference(AppState *state);
int runExtractorInspection(AppState *state, const CommandLine &command);
bool readBinaryFile(const std::wstring &path,
                    std::vector<std::uint8_t> *bytes, std::wstring *error);
std::wstring updateTarget(const AppState &state,
                          const kiki::native::update::Component &component);
bool componentMatchesScope(const kiki::native::update::Component &component,
                           UpdateScope scope);
const wchar_t *updateScopeName(UpdateScope scope);
void removePendingDirectory(const fs::path &pending,
                            const fs::path &updates);
std::wstring updateId();
bool startUpdateHelper(const std::wstring &helper,
                       const std::wstring &journal, DWORD parent,
                       const std::wstring &workingDirectory,
                       std::wstring *error);
bool stageVerifiedUpdate(AppState *state,
                         const kiki::native::update::Contract &contract,
                         const std::string &envelope, bool includeVpxPackage,
                         bool deferRestart, UpdateCheckSummary *summary,
                         std::wstring *message, std::wstring *error,
                         const UpdateProgressCallback &progress = {});
int checkUpdate(AppState *state, const CommandLine &command,
                UpdateCheckSummary *summary = nullptr,
                const UpdateProgressCallback &progress = {});
// --check-edition-update and --apply-edition-update: the edition's own update
// source without a window. The apply prepares the restart that the next start
// of Gadget offers; it refuses while Visual Pinball or another Gadget runs.
int runEditionUpdateCommand(AppState *state, bool apply);
// --check-edition-support and --install-edition-support: the edition's own VPX
// support for the selected Visual Pinball, without a window or prompts.
int runEditionSupportCommand(AppState *state, bool install);
void writeConsole(const std::wstring &text, bool error = false);
std::wstring diagnosticText(const AppState &state);
std::wstring controlText(HWND window, int id);
void setControlText(HWND window, int id, const std::wstring &text);
void applySharedSetupSelectionsToLegacyConsumers(AppState *state);
bool persistSharedSetupSelections(
    AppState *state,
    const kiki::native::setup_selections::Locations &selections,
    std::wstring *error = nullptr);
bool rememberSelectedVpxExecutable(AppState *state,
                                   const std::wstring &executable,
                                   std::wstring *error = nullptr);
bool rememberSelectedTablesDirectory(AppState *state,
                                     const std::wstring &directory,
                                     std::wstring *error = nullptr);
bool rememberSelectedRuntimeLibrary(AppState *state,
                                    const std::wstring &runtime,
                                    std::wstring *error = nullptr);
void appendStatus(AppState *state, const std::wstring &message);
void readSettingsFromControls(AppState *state);
void writeSettingsToControls(AppState *state);
std::wstring choosePath(HWND owner, bool directory, const wchar_t *title,
                        const PathPicker &picker = {});
std::wstring chooseDashboardArtwork(HWND owner, const std::wstring &startIn);
/* Where an imported Stern SD image or Kiki ROM package most likely sits:
 * the library's downloads folder, else the tables folder's, else the shell
 * Downloads folder; "" when none of them exists. */
std::wstring importDownloadsFolder(const AppState *state);
std::wstring backupTimestamp();
bool chooseAndConfigureRuntime(AppState *state);
std::wstring sharedRuntimeDestination(AppState *state);
bool configureSelectedRuntime(AppState *state, const std::wstring &selected,
                              bool replaceShared, std::wstring *error);
bool confirmRuntimeForUse(AppState *state);
void setRunningUi(AppState *state, bool running);
void syncToolkitToggle(AppState *state);
void syncSecondScreenToggle(AppState *state);
void startInputMonitoring(AppState *state);
void stopInputMonitoring(AppState *state);
void handleBindingInput(AppState *state, kiki::native::bindings::Input input);
void runBindingAction(AppState *state, size_t action);
void showOptions(AppState *state, bool keybindings = false);
void showMachineSetup(AppState *state, HWND owner = nullptr);
void offerInstalledTableLayout(AppState *state, const std::wstring &table, bool kikiTable);
void logInPlayerSlot(AppState *state, size_t slot);
void finishVpxLaunchPreparation(AppState *state);
bool runTableAction(AppState *state, std::function<std::wstring()> task);
/* Gathers the preparation choices for a table on the preparation worker,
 * with progress and Cancel, then opens the chooser on the UI thread. False
 * when another preparation is running. */
bool chooseTableAction(AppState *state, HWND owner, const std::filesystem::path &player,
                       const std::filesystem::path &table);
void beginTableLoading(AppState *state, const std::wstring &table);
void serviceTableLoading(AppState *state);
void explainTableRetry(AppState *state, const std::wstring &reason);
void logInActivePlayer(AppState *state);
void syncLoginScanner(AppState *state);
void serviceLoginScanner(AppState *state);
std::string viewerPlayerUuid(AppState *state, const kiki::native::ic::PlayerStore &players);
void startRuntime(AppState *state, ULONGLONG requestedAt = 0);
// Starts a registered table's system in the same session owner as a ROM.
void startSystemRuntime(AppState *state, const std::wstring &title, const std::wstring &tableFile, ULONGLONG requestedAt);
/* Asks a system start that is still waiting to give up; its completion then
 * reports the cancel. False when no such start is running. */
bool cancelSystemStart(AppState *state);
/* True when a table launch must not start now: an in-app game is running
 * (its stop starts), still stopping, failed its last shutdown, or the window
 * is closing. Tells the user in the status text; never queues the launch. */
bool refuseLaunchForSystemGame(AppState *state);
bool waitForRomStop(AppState *state, const std::function<void()> &resume);
ULONGLONG beginRomLoading(AppState *state, const std::wstring &gameIdentity, ULONGLONG requestedAt = 0);
void serviceRomLoading(AppState *state);
void finishRomLoading(AppState *state);
void stopRuntime(AppState *state);
void tapSwitch(AppState *state);
void tapKnownSwitch(AppState *state, const wchar_t *manualId);
void tapQuickSwitch(AppState *state,
                    kiki::native::quick_switch::Action action);
HWND addControl(HWND window, HFONT font, DWORD extended, const wchar_t *kind,
                const wchar_t *text, DWORD style, int id);
bool highContrastEnabled();
int dpiPixels(UINT dpi, int logicalPixels);
int dpiLogical(UINT dpi, int physicalPixels);
void createFonts(AppState *state);
void createThemeBrushes(AppState *state);
LaunchpadPalette launchpadPalette(const AppState *state);
COLORREF colorRef(UINT32 color);
COLORREF blendColor(COLORREF start, COLORREF end, int numerator,
                    int denominator);
kiki::native::DialogTheme dialogTheme(const AppState *state);
void redrawWindowAndChildren(HWND window);
void applyWindowChrome(AppState *state);
HWND addPageControl(AppState *state, HFONT font, DWORD extended,
                    const wchar_t *kind, const wchar_t *text, DWORD style,
                    int id);
void moveControl(HWND window, int id, int x, int y, int width, int height);
void roundControlWindow(HWND window, int id, int logicalRadius);
void softenSimpleControl(HWND window, int id);
void showLaunchpad(AppState *state);
void layoutControls(AppState *state);
/* Keeps the runtime a VPX support install is about to replace as LED
 * Replay's previous runtime. */
void setAsidePreviousRuntime(const VpxSetupContext &context);
void createControls(AppState *state);
std::wstring rootDisplayName(const kiki::native::inspect::RootReport &root);
int selectedSimpleTableIndex(const AppState *state);
const kiki::native::TableEntry *selectedSimpleTable(AppState *state);
const kiki::launchpad::dashboard::PresentedItem *dashboardPresentation(
    const AppState *state, size_t index);

void cleanupFinishedUpdates(AppState *state);

}  // namespace kiki::gadget_app
