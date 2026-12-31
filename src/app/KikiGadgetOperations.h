#pragma once

#include "KikiGadgetOperations1.h"
#include "KikiGadgetOperations2.h"
#include "KikiGadgetOperations3.h"

namespace kiki::gadget_app {
void syncVpxPlayers(AppState *state);
std::wstring savePlayerKey(AppState *state, size_t slot, const native::bindings::Assignment &binding);
void serviceAvailableUpdates(AppState *state);
void setSharedAccess(AppState *state, bool verified);
bool setUpdateNotifications(AppState *state, bool enabled);
void appendUpdateNotificationsMenu(AppState *state, HMENU menu);
bool hasAvailableUpdates(const AppState *state);
void invalidateAvailableUpdateBadges(AppState *state);
void completeAvailableUpdate(AppState *state, native::update_availability::Kind kind,
    const std::wstring &identity, const std::wstring &revision);
enum class NodeLcdSetup { Extraction, RunRom, Table };
bool prepareNodeLcdBank(AppState *state, const std::wstring &profile,
    const std::wstring &table, NodeLcdSetup reason, std::function<void()> continuation = {});
void finishNodeLcdBank(AppState *state, std::unique_ptr<ArtworkWorkResult> result);
bool prepareNodeLcdTable(AppState *state, const std::wstring &table);
kiki::native::achievements::ContextWork captureLibraryContext(
    AppState *state, std::function<void(const std::string &)> selectPlayer = {}, bool includeGames = true,
    bool includePlayers = true, bool includeHistoricalScores = false);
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
