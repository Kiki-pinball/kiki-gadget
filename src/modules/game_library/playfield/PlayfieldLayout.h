#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::game_library::playfield {

struct Point {
    double x = 0.0;
    double y = 0.0;
};

/* Every spot a lamp is placed in, in file order. The `lamps` maps below keep
 * the first spot for the views that draw one marker per device; a device the
 * firmware tests in several spots (Deadpool LE's speaker pixels light both
 * speaker rings) lists them all here. The bundle files keep the full list;
 * a table's authored playfield.json stores one spot per device. */
using Placements = std::map<std::wstring, std::vector<Point>>;

struct Overlay {
    std::wstring image;
    std::map<std::wstring, Point> lamps;
    std::map<std::wstring, Point> switches;
    std::map<std::wstring, Point> drivers;
    std::map<std::wstring, Point> servos;
    std::map<std::wstring, Point> motors;
    Placements lampPlacements;
};

struct Layout {
    int schemaVersion = 1;
    std::wstring image = L"playfield.png";
    std::map<std::wstring, Point> lamps;
    std::map<std::wstring, Point> switches;
    std::map<std::wstring, Point> drivers;
    std::map<std::wstring, Point> servos;
    std::map<std::wstring, Point> motors;
    Placements lampPlacements;
    // Firmware profiles can describe several physical surfaces. The flat maps
    // above remain the editable primary playfield for existing callers.
    std::vector<Overlay> overlays;
};

std::wstring metadataDirectory(const std::wstring &tableDirectory);
std::wstring imagePath(const std::wstring &tableDirectory);
std::wstring layoutPath(const std::wstring &tableDirectory);
// Firmware paths resolve within the selected game executable's directory.
// An explicit overlay wins; otherwise discover diagnostic artwork by edition.
std::wstring firmwareImagePath(const std::wstring &gamePath,
                               const std::wstring &profileId,
                               const Layout &layout,
                               std::wstring *error = nullptr);
std::wstring firmwareArtworkPath(const std::wstring &gamePath,
                                 const std::wstring &gameRelativePath);
struct FirmwareLamp {
    std::wstring manualId;
    int slot = -1;
    int index = -1;
    std::wstring name;
};

// Read service-menu coordinates and match names/bank positions to this profile's
// inventory. This is an in-memory seed; authored layouts remain authoritative.
bool loadFirmwareForGame(const std::wstring &gamePath,
                         const std::wstring &profileId,
                         const std::vector<FirmwareLamp> &lamps,
                         Layout *layout);

/* A game advertises topper support by providing a distinct overlay whose
 * artwork identifies it as a topper. Gadget does not maintain a game list. */
int topperOverlayIndex(const Layout &layout);
/* A game's expression lighting is a distinct overlay whose artwork names the
 * surface: the firmware's speaker-panel test image (LE speaker rings) or an "expression" surface. -1 when the layout has none. */
int expressionOverlayIndex(const Layout &layout);

// playfield.json is authoritative. ui_profile_firmware.json is accepted as a
// read-only seed so profile-generator output can be promoted by pressing Save.
bool loadForTable(const std::wstring &tableDirectory, Layout *layout,
                  std::wstring *sourcePath = nullptr,
                  std::wstring *error = nullptr);
bool saveForTable(const std::wstring &tableDirectory, const Layout &layout,
                  std::wstring *error = nullptr);
bool loadBuiltInForTable(const std::wstring &tableTitle, Layout *layout,
                         std::wstring *profile = nullptr,
                         std::wstring *error = nullptr);
/* Re-keys a bundle layout from wire addresses to manual ids through the
 * bundle's inventory.json bytes; the Lights, Switches and Mechanisms views
 * key devices by manual id. Returns false when the inventory is unreadable,
 * leaving the layout keyed by address. */
bool remapLayoutToManualIds(Layout *layout, std::string_view inventoryJson);

}  // namespace kiki::game_library::playfield
