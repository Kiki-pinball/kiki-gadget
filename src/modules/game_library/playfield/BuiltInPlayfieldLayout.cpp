#include "PlayfieldLayout.h"

#include "PlayfieldLayoutSerialization.h"
#include "core/Json.h"
#include "platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <cwctype>
#include <map>
#include <string>

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

namespace kiki::game_library::playfield {
namespace {

namespace json = kiki::native::json;

const void *resourceBytes(int resourceId, DWORD *size) {
    HMODULE module = GetModuleHandleW(nullptr);
    HRSRC resource = FindResourceW(module, MAKEINTRESOURCEW(resourceId),
                                   MAKEINTRESOURCEW(10));
    if (!resource) return nullptr;
    HGLOBAL loaded = LoadResource(module, resource);
    *size = SizeofResource(module, resource);
    return loaded ? LockResource(loaded) : nullptr;
}

std::wstring upper(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t c) { return std::towupper(c); });
    return value;
}

// Layouts key devices by wire address, but the Lights view keys them by
// manual id, so map each section's addresses back to manual ids from the
// bundle inventory. Two addresses can share a manual id; the last one wins,
// which is all the display can show anyway.
struct AddressMaps {
    std::map<std::wstring, std::wstring> lamps, switches, drivers;
};

bool parseInventoryMaps(std::string_view bytes, AddressMaps *maps) {
    json::Value document;
    if (!json::parse(bytes, &document, nullptr, 8u * 1024 * 1024) ||
        !document.isObject())
        return false;
    struct Target { const char *section; std::map<std::wstring, std::wstring> *out; };
    for (const Target &target : {Target{"lamps", &maps->lamps},
                                 Target{"switches", &maps->switches},
                                 Target{"drivers", &maps->drivers}}) {
        const json::Value *rows = document.find(target.section);
        if (!rows || !rows->isArray()) continue;
        for (const json::Value &row : rows->array()) {
            if (!row.isObject()) continue;
            const json::Value *id = row.find("id");
            const json::Value *address = row.find("address");
            if (!id || !id->isString() || !address || !address->isString() ||
                address->string().empty())
                continue;
            (*target.out)[upper(kiki::native::wide(address->string()))] =
                upper(kiki::native::wide(id->string()));
        }
    }
    return true;
}

bool loadInventoryMaps(int inventoryId, AddressMaps *maps) {
    DWORD size = 0;
    const void *data = resourceBytes(inventoryId, &size);
    if (!data || !size) return false;
    return parseInventoryMaps(
        std::string_view(static_cast<const char *>(data), size), maps);
}

void remapSection(std::map<std::wstring, Point> *positions,
                  const std::map<std::wstring, std::wstring> &addressToId) {
    if (positions->empty() || addressToId.empty()) return;
    std::map<std::wstring, Point> remapped;
    for (const auto &[key, point] : *positions) {
        const auto found = addressToId.find(key);
        remapped[found != addressToId.end() ? found->second : key] = point;
    }
    *positions = std::move(remapped);
}

void remapPlacements(Placements *placements,
                     const std::map<std::wstring, std::wstring> &addressToId) {
    if (placements->empty() || addressToId.empty()) return;
    Placements remapped;
    for (auto &[key, spots] : *placements) {
        const auto found = addressToId.find(key);
        remapped[found != addressToId.end() ? found->second : key] =
            std::move(spots);
    }
    *placements = std::move(remapped);
}

void remapLayout(Layout *layout, const AddressMaps &maps) {
    remapPlacements(&layout->lampPlacements, maps.lamps);
    for (Overlay &overlay : layout->overlays)
        remapPlacements(&overlay.lampPlacements, maps.lamps);
    auto apply = [&](std::map<std::wstring, Point> &lamps,
                     std::map<std::wstring, Point> &switches,
                     std::map<std::wstring, Point> &drivers,
                     std::map<std::wstring, Point> &servos,
                     std::map<std::wstring, Point> &motors) {
        remapSection(&lamps, maps.lamps);
        remapSection(&switches, maps.switches);
        remapSection(&drivers, maps.drivers);
        remapSection(&servos, maps.drivers);
        remapSection(&motors, maps.drivers);
    };
    apply(layout->lamps, layout->switches, layout->drivers, layout->servos,
          layout->motors);
    for (Overlay &overlay : layout->overlays)
        apply(overlay.lamps, overlay.switches, overlay.drivers, overlay.servos,
              overlay.motors);
}

}  // namespace

bool loadBuiltInForTable(const std::wstring &tableTitle, Layout *layout,
                         std::wstring *profile, std::wstring *error) {
    if (!layout) return false;
    std::wstring lowered = tableTitle;
    std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                   [](wchar_t value) { return std::towlower(value); });
    int resourceId = 0;
    std::wstring selectedProfile;
    if (lowered.find(L"deadpool") != std::wstring::npos) {
        resourceId = 9101;
        selectedProfile = L"DEADPOOL_LE/1.16.0";
    }
    if (!resourceId) {
        if (error) error->clear();
        return false;
    }
    DWORD size = 0;
    const void *data = resourceBytes(resourceId, &size);
    if (!data || !size) {
        if (error) *error = L"The built-in playfield profile is unreadable.";
        return false;
    }
    if (!loadLayoutText(
            std::string_view(static_cast<const char *>(data), size), layout,
            error))
        return false;
    AddressMaps maps;
    if (loadInventoryMaps(resourceId + 10, &maps)) remapLayout(layout, maps);
    if (profile) *profile = std::move(selectedProfile);
    return true;
}

bool remapLayoutToManualIds(Layout *layout, std::string_view inventoryJson) {
    if (!layout) return false;
    AddressMaps maps;
    if (!parseInventoryMaps(inventoryJson, &maps)) return false;
    remapLayout(layout, maps);
    return true;
}

}  // namespace kiki::game_library::playfield
