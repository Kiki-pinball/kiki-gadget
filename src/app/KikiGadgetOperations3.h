#pragma once

#include "KikiGadgetState.h"

namespace kiki::native::single_instance { class Guard; }

namespace kiki::gadget_app {

std::wstring storageParent(const AppState *state, const wchar_t *kind);
bool chooseStorageDefaults(AppState *state, bool firstSetup);
bool prepareTableStorage(AppState *state, const std::wstring &table, bool newWorkspace = false);
void moveSelectedTableStorage(AppState *state);
void finishStorageMove(AppState *state);

void showExtractionProgress(AppState *state, bool installsRomSet = false);
void updateExtractionProgress(AppState *state,
                              const kiki::native::extract::Progress &progress);
void closeExtractionProgress(AppState *state);
bool romSetRuntimeReady(AppState *state, bool extended = false,
                        kiki::native::RuntimeProbe *checked = nullptr);
bool ensureRomSetForLaunch(AppState *state, const std::wstring &root,
                           kiki::native::RuntimeProbe *checked = nullptr);
void convertLegacyLibrary(AppState *state);
void convertNextLegacyGame(AppState *state);
void finishRomSetConversion(AppState *state, const ExtractionWorkResult &result);
void completeImportSuccess(AppState *state, const std::wstring &destination);
void finishExtractionWork(AppState *state,
                          std::unique_ptr<ExtractionWorkResult> result);
void previewImport(AppState *state);
void applyImport(AppState *state, bool skipConfirmation = false);
std::wstring addGameFolderName(const std::wstring &source);
std::wstring importLandingLeaf(const std::wstring &source,
                               std::wstring *detectedName, bool *romSet = nullptr);
void createAddGameSourceControls(HWND window,
                                 const AddGameSourceContext *context);
void drawAddGameSourceButton(const DRAWITEMSTRUCT *item,
                             const AddGameSourceContext *context);
void paintAddGameSourceWindow(HWND window,
                              const AddGameSourceContext *context);
LRESULT CALLBACK addGameSourceProcedure(HWND window, UINT message,
                                        WPARAM wParam, LPARAM lParam);
int chooseAddGameSource(HWND owner);
bool chooseTableFolderName(
    AppState *state, const std::wstring &detectedName,
    kiki::native::stern::SetupSource source, std::wstring *folderName,
    const kiki::native::stern::DestinationOffer *destination = nullptr,
    std::wstring *destinationTableDirectory = nullptr);
bool chooseCompletelyBlankTableSource(
    AppState *state, std::wstring *blankTableSource);
void configureSelectedStandaloneRootForVpx(AppState *state, bool chooseExistingOnly = false);
/* Names the table folder for an SD-card image, ROM package, or ZIP and
 * starts a verified installation. Shared by the archive choice of Add
 * game and by a finished Stern download. */
void beginArchiveImport(AppState *state, const std::wstring &source,
                        const ArchiveImportHints &hints = {});
bool recordInstalledTable(AppState *state, const std::wstring &path);
void beginAddGame(AppState *state);
void addGameGuided(AppState *state);
void showRuntimeOptionsWindow(AppState *state);
void showGameRuntimeOptionsWindow(AppState *state);
void beginManualExtractionForSelected(AppState *state);
void removeSelectedGameFromLibrary(AppState *state);
void renameSelectedDashboardItem(AppState *state);
void toggleSelectedDashboardFavorite(AppState *state);
void chooseArtworkForSelectedDashboardItem(AppState *state);
void applyArtworkForSelectedDashboardItem(AppState *state, const std::wstring &artwork);
void findArtworkForSelectedDashboardItem(AppState *state);
void beginVpsSearch(AppState *state);
void removeArtworkFromSelectedDashboardItem(AppState *state);
bool saveUpdateSource(AppState *state);
const wchar_t *updateActionLabel(UpdateUiState state);
void setUpdateUi(AppState *state, UpdateUiState uiState,
                 const std::wstring &detail);
bool recoverPreparedUpdate(AppState *state);
void showUpdateProgress(
    AppState *state,
    const kiki::native::update_progress::State &progressState);
void closeUpdateProgress(AppState *state);
bool writeSmallUtf8File(const std::wstring &path, const std::wstring &text);
bool readSmallUtf8File(const std::wstring &path, std::wstring *text);
std::wstring installedReleaseNotesPath(const AppState &state);
LRESULT CALLBACK releaseNotesProcedure(HWND window, UINT message,
                                       WPARAM wParam, LPARAM lParam);
void showReleaseNotes(AppState *state, bool requested = false);
bool startPreparedUpdate(AppState *state);
bool chooseUpdateChoice(HWND owner, UpdateChoice *choice);
void beginUpdateWork(AppState *state, bool apply,
                     UpdateScope scope = UpdateScope::All);
void offerUpdateNow(AppState *state);
void finishUpdateWork(AppState *state,
                      std::unique_ptr<UpdateWorkResult> result);
void releaseRenderTarget(AppState *state);
void paintShell(AppState *state);
void drawGameCard(const DRAWITEMSTRUCT *item);
void drawRomReadinessIcon(HDC device, const RECT &bounds, bool ready);
void drawVpxReadinessIcon(HDC device, const RECT &bounds, bool ready);
void drawTableTitleBackground(HDC device, const RECT &bounds, int radius);
void drawTableItem(const DRAWITEMSTRUCT *item);
kiki::launchpad::dashboard::SquareCardGrid galleryGrid(HWND window);
int galleryColumns(HWND window);
RECT galleryCardRect(HWND window, int index);
void rebuildGalleryConfigurationTooltips(HWND gallery);
void repositionGalleryConfigurationTooltips(HWND gallery);
LRESULT CALLBACK gameGalleryProcedure(HWND window, UINT message,
                                      WPARAM wParam, LPARAM lParam);
void drawButton(const DRAWITEMSTRUCT *item);
LRESULT CALLBACK detailProcedure(HWND window, UINT message, WPARAM wParam,
                                 LPARAM lParam);
bool isMaintenanceCommand(int id);
bool isLaunchpadCommand(int id);
void handleMaintenanceCommand(AppState *state, int id);
void handleLaunchpadCommand(AppState *state, int id);
void handleGameCommand(AppState *state, int id, WPARAM wParam);
bool handleMainWindowAsyncMessage(AppState *state, UINT message,
                                  LPARAM lParam);
LRESULT mainWindowHitTest(AppState *state, WPARAM wParam, LPARAM lParam);
LRESULT mainWindowSetCursor(AppState *state, WPARAM wParam, LPARAM lParam);
bool handleMainWindowLogoClick(AppState *state, LPARAM lParam);
void createMainWindow(AppState *state);
void finishRuntimeStart(AppState *state);
void serviceMainWindowTimer(AppState *state, WPARAM timer);
void closeMainWindow(AppState *state);
void abandonStoppingGame(AppState *state);
void armCloseDeadline(AppState *state);
void serviceCloseWatchdog(AppState *state);
void destroyMainWindow(AppState *state);
LRESULT CALLBACK windowProcedure(HWND window, UINT message, WPARAM wParam,
                                 LPARAM lParam);
int runWindow(HINSTANCE instance, AppState *state, int showCommand,
              bool autoStart, const std::wstring &replayLogPath,
              kiki::native::single_instance::Guard &instanceGuard);
int runHeadless(AppState *state);
bool runUpdateHelperCommand(const std::vector<std::wstring> &arguments,
                            int *exitCode);
std::wstring commandLineUsage();

}  // namespace kiki::gadget_app
