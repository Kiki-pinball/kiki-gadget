#pragma once

#include "KikiGadgetOperations1.h"
#include "KikiGadgetOperations2.h"
#include "KikiGadgetOperations3.h"

namespace kiki::gadget_app {
void showPinFusionDisplaySettings(AppState *state);
void serviceAvailableUpdates(AppState *state);
void setSharedAccess(AppState *state, bool verified);
bool checkSelectedTableUpdates(AppState *state, bool manual = false);
bool setUpdateNotifications(AppState *state, bool enabled);
void appendUpdateNotificationsMenu(AppState *state, HMENU menu);
void appendTableUpdateNotificationsMenu(AppState *state, HMENU menu);
void toggleSelectedTableUpdateNotifications(AppState *state);
bool hasAvailableUpdates(const AppState *state, const std::wstring &directory = {}, bool driveOnly = false);
bool showAvailableUpdates(AppState *state, const std::wstring &directory = {}, bool driveOnly = false);
RECT availableUpdateBadgeRect(RECT bounds, UINT dpi);
void paintAvailableUpdateBadge(AppState *state, HDC device, RECT bounds);
void paintGameUpdateButton(AppState *state, const DRAWITEMSTRUCT *item);
void invalidateAvailableUpdateBadges(AppState *state);
void invalidateGameUpdateBadges(AppState *state);
void completeAvailableUpdate(AppState *state, native::update_availability::Kind kind,
    const std::wstring &identity, const std::wstring &revision);
void completeDriveTableUpdates(AppState *state, const std::wstring &directory, const std::wstring &path);
enum class NodeLcdSetup { Extraction, RunRom, Table };
bool prepareNodeLcdBank(AppState *state, const std::wstring &profile,
    const std::wstring &table, NodeLcdSetup reason, std::function<void()> continuation = {});
void finishNodeLcdBank(AppState *state, std::unique_ptr<ArtworkWorkResult> result);
bool prepareNodeLcdTable(AppState *state, const std::wstring &table);
kiki::native::achievements::ContextWork captureLibraryContext(
    AppState *state, std::function<void(const std::string &)> selectPlayer = {}, bool includeGames = true,
    bool includePlayers = true, bool includeHistoricalScores = false);
void beginLibraryPreparation(AppState *state);
void finishLibraryPreparation(AppState *state);
void beginStartupLibrary(AppState *state);
void finishSelectedGamePreparation(AppState *state);
bool waitForSelectedGamePreparation(AppState *state, std::function<void()> continuation);
void runInVpxAction(AppState *state);
void refreshRunInVpxAction(AppState *state);
void highlightVpxNextStep(AppState *state);
void finishStartupLibrary(AppState *state);
void finishVpxStatusRefresh(AppState *state);
void ensureLibraryViewsInitialized(AppState *state);
}
