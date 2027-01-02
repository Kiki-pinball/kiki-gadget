#pragma once
#include "KikiGadgetState.h"

namespace kiki::gadget_app {
void showSelectedRomVersions(AppState *state);
bool gameUpdateBusy(AppState *state);
bool offerGameAccessRepair(AppState *state, const std::wstring &error);
void downloadGameVersions(AppState *state, const std::wstring &directory, const std::wstring &gameId);
void importGameVersion(AppState *state, const std::wstring &source, const ArchiveImportHints &hints,
                       const std::wstring &directory, bool skipConfirmation = true,
                       const std::wstring &launchTable = {});
void searchGameTables(AppState *state, const std::wstring &query);
AvailableUpdates checkComponentFeed(const std::wstring &feed, const std::wstring &data,
                                    const std::atomic<bool> &cancel);
} // namespace kiki::gadget_app
