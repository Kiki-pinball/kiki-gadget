#pragma once

#include "modules/vpx/table_script/TableIntegration.h"
#include <map>
#include <string>
#include <vector>

namespace kiki::gadget_app {
using TableIntegration = kiki::native::table_script::Integration;
struct TableIntegrationCheck {
    std::wstring directory, table, fingerprint, detail;
    TableIntegration integration = TableIntegration::Unknown;
    kiki::native::table_script::PinMameRom pinMameRom;
    /* True after the script was read successfully and the file did not
     * change during the read. Only inspected results are persisted; a
     * failed read stays session-local and retries at the next logical
     * point. */
    bool inspected = false;
};
using TableIntegrationResults = std::vector<TableIntegrationCheck>;
struct AppState;
void queueInstalledTableLayout(AppState *state, const std::wstring &path);
void identifyTableForLaunch(AppState *state);
void beginTableIntegrationScan(AppState *state);
void finishTableIntegrationScan(AppState *state);
bool selectedTableUsesKiki(AppState *state);
bool libraryHasVpxTables(const AppState *state);
void chooseSelectedTableIntegration(AppState *state);
int tableIntegrationBadgeWidth(HDC device, HFONT font, UINT dpi,
    TableIntegration integration, kiki::native::table_script::RomRequirement requirement);
void drawTableIntegrationBadge(HDC device, const RECT &bounds, UINT dpi,
    HFONT font, TableIntegration integration, kiki::native::table_script::RomRequirement requirement);
} // namespace kiki::gadget_app
