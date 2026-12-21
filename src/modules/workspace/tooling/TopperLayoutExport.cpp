#include "TopperExportDetail.h"
#include "TopperLayoutExport.h"

#include "core/Json.h"
#include "modules/game_library/playfield/PlayfieldLayout.h"
#include "modules/game_library/playfield/PlayfieldLayoutSerialization.h"
#include "platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <cstdio>
#include <cwctype>
#include <filesystem>
#include <map>

namespace kiki::native::topper_export {
namespace {

namespace fs = std::filesystem;
namespace json = kiki::native::json;
namespace playfield = kiki::game_library::playfield;

struct InventoryRow {
    int manualId = -1;
    std::string name;
    std::string kind;
};

std::wstring upper(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t c) { return std::towupper(c); });
    return value;
}

/* The bundle inventory keys the lamp rows the export needs: manual number
 * (the id the plugin samples), name (RGB channels share a stem) and kind. */
bool parseInventoryRows(std::string_view bytes,
                        std::map<std::wstring, InventoryRow> *byAddress) {
    json::Value document;
    if (!json::parse(bytes, &document, nullptr, 8u * 1024 * 1024) ||
        !document.isObject())
        return false;
    const json::Value *rows = document.find("lamps");
    if (!rows || !rows->isArray()) return false;
    for (const json::Value &row : rows->array()) {
        if (!row.isObject()) continue;
        const json::Value *id = row.find("id");
        const json::Value *address = row.find("address");
        if (!id || !id->isString() || !address || !address->isString())
            continue;
        InventoryRow entry;
        try {
            entry.manualId = std::stoi(id->string());
        } catch (const std::exception &) {
            continue;  // Only numeric manual ids reach the plugin's sampler.
        }
        if (const json::Value *name = row.find("name"); name && name->isString())
            entry.name = name->string();
        if (const json::Value *kind = row.find("kind"); kind && kind->isString())
            entry.kind = kind->string();
        (*byAddress)[upper(wide(address->string()))] = std::move(entry);
    }
    return true;
}

std::string jsonEscaped(const std::string &text) {
    std::string result;
    for (const char c : text) {
        if (c == '"' || c == '\\') result.push_back('\\');
        if (static_cast<unsigned char>(c) >= 0x20) result.push_back(c);
    }
    return result;
}

struct RgbGroup {
    int red = -1, green = -1, blue = -1;
    double x = 0.0, y = 0.0;
    int channels = 0;
};

std::string monoEntry(int manualId, double x, double y,
                      const std::string &name) {
    char line[256];
    snprintf(line, sizeof(line),
             "    {\"lamp\": %d, \"x\": %.4f, \"y\": %.4f, \"name\": \"%s\"},\n",
             manualId, x, y, jsonEscaped(name).c_str());
    return line;
}

std::string rgbEntry(const RgbGroup &group, double x, double y,
                     const std::string &name) {
    char line[256];
    snprintf(line, sizeof(line),
             "    {\"r\": %d, \"g\": %d, \"b\": %d, \"x\": %.4f, \"y\": %.4f, "
             "\"name\": \"%s\"},\n",
             group.red, group.green, group.blue, x, y,
             jsonEscaped(name).c_str());
    return line;
}

}  // namespace

bool exportTopperHandoff(const playfield_bundles::Provider &provider,
                         std::wstring_view profileId,
                         const std::wstring &outputDirectory,
                         ExportedTopper *exported,
                         std::wstring *error) {
    if (error) error->clear();
    if (exported) *exported = {};
    const size_t slash = profileId.find(L'/');
    const std::string model = utf8(std::wstring(
        slash == std::wstring_view::npos ? profileId
                                         : profileId.substr(0, slash)));
    if (model.empty()) return false;
    /* A hand-authored presentation (production artwork with lamp
     * positions placed on it) beats anything derived from the diagnostic
     * overlay, whose lamp positions are a service-menu grid. */
    bool presentationHandled = false;
    const bool presentationOk = detail::exportPresentation(
        provider, model, outputDirectory, exported, error,
        &presentationHandled);
    if (presentationHandled) return presentationOk;
    std::string layoutBytes;
    if (!provider.read(model, "layout.json", &layoutBytes))
        return false;  // No bundle for this game: quietly no topper.
    playfield::Layout layout;
    if (!playfield::loadLayoutText(layoutBytes, &layout, error)) return false;
    const int overlayIndex = playfield::topperOverlayIndex(layout);
    if (overlayIndex < 0) return false;  // The game has no topper overlay.
    const playfield::Overlay &overlay =
        layout.overlays[static_cast<size_t>(overlayIndex)];

    std::map<std::wstring, InventoryRow> inventory;
    std::string inventoryBytes;
    if (!provider.read(model, "inventory.json", &inventoryBytes) ||
        !parseInventoryRows(inventoryBytes, &inventory)) {
        if (error)
            *error = L"The bundle inventory for " + std::wstring(profileId) +
                     L" is unreadable.";
        return false;
    }

    /* Fold RGB channel lamps into one package per name stem; everything else
     * is a mono entry. Both stay ordered for a stable, diffable export. */
    std::map<std::string, RgbGroup> groups;
    std::string monoEntries;
    for (const auto &[address, point] : overlay.lamps) {
        const auto row = inventory.find(upper(address));
        if (row == inventory.end() || row->second.manualId < 0) continue;
        const std::string &kind = row->second.kind;
        const bool rgb =
            kind == "RGB_R" || kind == "RGB_G" || kind == "RGB_B";
        if (rgb) {
            std::string stem = row->second.name;
            if (stem.size() >= 2 && stem[stem.size() - 2] == '-')
                stem.resize(stem.size() - 2);
            RgbGroup &group = groups[stem];
            (kind == "RGB_R"   ? group.red
             : kind == "RGB_G" ? group.green
                               : group.blue) = row->second.manualId;
            group.x += point.x;
            group.y += point.y;
            group.channels++;
            continue;
        }
        monoEntries += monoEntry(row->second.manualId, point.x, point.y,
                                 row->second.name);
    }
    std::string entries = std::move(monoEntries);
    int entryCount = 0;
    for (auto &[stem, group] : groups) {
        const double x = group.x / group.channels;
        const double y = group.y / group.channels;
        if (group.red < 0 || group.green < 0 || group.blue < 0) {
            /* An incomplete package (a channel missing from the overlay)
             * still lights as monos rather than vanishing. */
            for (const int channel : {group.red, group.green, group.blue})
                if (channel >= 0) entries += monoEntry(channel, x, y, stem);
        } else {
            entries += rgbEntry(group, x, y, stem);
        }
    }
    entryCount = static_cast<int>(std::count(entries.begin(), entries.end(),
                                             '\n'));
    if (!entries.empty()) entries.resize(entries.size() - 2);  // last ",\n"

    playfield_bundles::Store store(&provider, std::wstring());
    const std::optional<std::string> artwork =
        store.artworkBytes(model, overlayIndex);
    if (!artwork || artwork->empty()) {
        if (error)
            *error = L"The topper artwork for " + std::wstring(profileId) +
                     L" is unreadable.";
        return false;
    }

    std::error_code directoryError;
    fs::create_directories(fs::path(outputDirectory), directoryError);
    const fs::path artworkPath = fs::path(outputDirectory) / L"topper.png";
    const fs::path layoutPath =
        fs::path(outputDirectory) / L"topper-layout.json";
    const std::string document =
        "{\n  \"version\": 1,\n  \"profileId\": \"" +
        jsonEscaped(utf8(std::wstring(profileId))) +
        "\",\n  \"image\": \"topper.png\",\n  \"lamps\": [\n" + entries +
        "\n  ]\n}\n";
    if (!detail::writeWholeFile(artworkPath, *artwork, error) ||
        !detail::writeWholeFile(layoutPath, document, error))
        return false;
    if (exported) {
        exported->layoutPath = layoutPath.wstring();
        exported->artworkPath = artworkPath.wstring();
        exported->entryCount = entryCount;
    }
    return true;
}

bool topperOverlayAvailable(const playfield_bundles::Provider &provider,
                            std::wstring_view profileId) {
    const size_t slash = profileId.find(L'/');
    const std::string model = utf8(std::wstring(
        slash == std::wstring_view::npos ? profileId
                                         : profileId.substr(0, slash)));
    std::string layoutBytes;
    if (model.empty()) return false;
    if (provider.read(model, "topper-presentation/topper-layout.json", &layoutBytes))
        return true;
    if (!provider.read(model, "layout.json", &layoutBytes)) return false;
    playfield::Layout layout;
    std::wstring error;
    return playfield::loadLayoutText(layoutBytes, &layout, &error) &&
           playfield::topperOverlayIndex(layout) >= 0;
}

}  // namespace kiki::native::topper_export
