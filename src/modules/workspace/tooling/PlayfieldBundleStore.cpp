#include "PlayfieldBundleStore.h"

#include "LayoutJson.h"
#include "core/Json.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;
namespace core = kiki::native::json;
namespace lj = kiki::native::layout_json;

namespace kiki::native::playfield_bundles {
namespace {

constexpr const char *kSections[] = {"lamps", "switches", "drivers",
                                     "servos", "motors"};
constexpr const char *kClasses[] = {"lamps", "switches", "drivers"};

std::string imageKey(const std::string &image) {
    std::string key;
    key.reserve(image.size());
    for (char c : image) key.push_back(c == '\\' ? '/' : char(std::tolower(
        static_cast<unsigned char>(c))));
    size_t start = key.find_first_not_of('/');
    size_t end = key.find_last_not_of('/');
    if (start == std::string::npos) return {};
    return key.substr(start, end - start + 1);
}

std::string label(const std::string &image) {
    std::string stem = fs::path(image).stem().string();
    for (char &c : stem) if (c == '_' || c == '-') c = ' ';
    // Trim.
    size_t a = stem.find_first_not_of(' ');
    size_t b = stem.find_last_not_of(' ');
    if (a == std::string::npos) return "Surface";
    stem = stem.substr(a, b - a + 1);
    bool boundary = true;
    for (char &c : stem) {
        if (c == ' ') { boundary = true; continue; }
        c = boundary ? char(std::toupper(static_cast<unsigned char>(c)))
                     : char(std::tolower(static_cast<unsigned char>(c)));
        boundary = false;
    }
    return stem;
}

std::optional<std::pair<int, int>> pngSize(const std::string &bytes) {
    if (bytes.size() < 24) return std::nullopt;
    static const unsigned char signature[8] = {0x89, 'P', 'N', 'G',
                                               '\r', '\n', 0x1A, '\n'};
    if (std::memcmp(bytes.data(), signature, 8) != 0) return std::nullopt;
    auto be = [&](size_t offset) {
        return (std::uint32_t(std::uint8_t(bytes[offset])) << 24) |
               (std::uint32_t(std::uint8_t(bytes[offset + 1])) << 16) |
               (std::uint32_t(std::uint8_t(bytes[offset + 2])) << 8) |
               std::uint32_t(std::uint8_t(bytes[offset + 3]));
    };
    const int width = int(be(16));
    const int height = int(be(20));
    if (width <= 0 || height <= 0) return std::nullopt;
    return std::make_pair(width, height);
}

bool isSection(const std::string &name) {
    for (const char *s : kSections) if (name == s) return true;
    return false;
}

bool localHeader(const fs::path &path, std::string *header) {
    std::ifstream input(path, std::ios::binary);
    if (!input) return false;
    char bytes[24];
    input.read(bytes, sizeof(bytes));
    header->assign(bytes, static_cast<size_t>(input.gcount()));
    return true;
}

struct Source {
    std::string platform, profileId, kikiLayout, syncedAt, deviceKeys;
    core::Value drawings;
    struct Artwork {
        std::string key, relative;
        std::optional<std::pair<int, int>> size;
    };
    std::vector<Artwork> artwork;
    const Artwork *artworkFor(const std::string &key) const {
        for (const auto &entry : artwork)
            if (entry.key == key) return &entry;
        return nullptr;
    }
};

bool readSource(const Provider &provider, const std::string &model, Source *out,
                bool probeArtwork = true) {
    std::string bytes;
    if (!provider.read(model, "source.json", &bytes)) return false;
    core::Value document;
    if (!core::parse(bytes, &document, nullptr, 4u * 1024 * 1024)) return false;
    if (const auto *v = document.find("drawings"); v && v->isObject())
        out->drawings = *v;
    if (const core::Value *v = document.find("platform"); v && v->isString())
        out->platform = v->string();
    if (const core::Value *v = document.find("profile_id"); v && v->isString())
        out->profileId = v->string();
    if (const core::Value *v = document.find("kiki_layout"); v && v->isString())
        out->kikiLayout = v->string();
    if (const core::Value *v = document.find("synced_at"); v && v->isString())
        out->syncedAt = v->string();
    if (const core::Value *v = document.find("device_keys"); v && v->isString())
        out->deviceKeys = v->string();
    if (const core::Value *v = document.find("artwork"); v && v->isObject()) {
        for (const auto &entry : v->object()) {
            std::string relative = entry.second.isString() ? entry.second.string() : std::string();
            std::string header;
            if (probeArtwork && !relative.empty() &&
                !provider.artworkHeader(model, "artwork/" + relative, &header))
                relative.clear();
            out->artwork.push_back({imageKey(entry.first), std::move(relative), pngSize(header)});
        }
    }
    return true;
}

core::Value stringValue(const std::string &text) { return core::Value(text); }

core::Value boolValue(bool value) { return core::Value(value); }

core::Value numberFromToken(const std::string &token) {
    return core::Value(core::Number{token});
}

}  // namespace

std::vector<std::string> DirectoryProvider::models() const {
    std::vector<std::string> found;
    std::error_code failure;
    for (const auto &entry : fs::directory_iterator(root_, failure)) {
        if (!entry.is_directory()) continue;
        if (fs::is_regular_file(entry.path() / "source.json", failure))
            found.push_back(entry.path().filename().string());
    }
    std::sort(found.begin(), found.end());
    return found;
}

bool DirectoryProvider::read(const std::string &model,
                             const std::string &relative,
                             std::string *bytes) const {
    fs::path path = fs::path(root_) / fs::path(model) / fs::path(relative);
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    std::stringstream buffer;
    buffer << file.rdbuf();
    *bytes = buffer.str();
    return true;
}

std::vector<std::string> OverlayProvider::models() const {
    auto models = base_->models();
    if (!overrideRoot_.empty()) {
        const auto local = DirectoryProvider(overrideRoot_).models();
        models.insert(models.end(), local.begin(), local.end());
    }
    std::sort(models.begin(), models.end());
    models.erase(std::unique(models.begin(), models.end()), models.end());
    return models;
}

bool OverlayProvider::read(const std::string &model,
                           const std::string &relative,
                           std::string *bytes) const {
    if (!overrideRoot_.empty()) {
        fs::path path = fs::path(overrideRoot_) / fs::path(model) /
                        fs::path(relative);
        std::ifstream file(path, std::ios::binary);
        if (file) {
            std::stringstream buffer;
            buffer << file.rdbuf();
            *bytes = buffer.str();
            return true;
        }
    }
    return base_->read(model, relative, bytes);
}

bool DirectoryProvider::artworkHeader(const std::string &model, const std::string &relative,
                                      std::string *header) const {
    return localHeader(fs::path(root_) / model / relative, header);
}

bool OverlayProvider::artworkHeader(const std::string &model, const std::string &relative,
                                    std::string *header) const {
    if (!overrideRoot_.empty() &&
        localHeader(fs::path(overrideRoot_) / model / relative, header)) return true;
    return base_->artworkHeader(model, relative, header);
}

std::string Store::sessionJson() const {
    core::Value::Array bundles;
    for (const std::string &model : provider_->models()) {
        Source source;
        if (!readSource(*provider_, model, &source)) continue;
        core::Value::Object entry;
        entry["game_id"] = stringValue(model);
        entry["manual_drawing"] = boolValue(source.drawings.isObject());
        entry["platform"] = stringValue(source.platform);
        entry["profile_id"] = stringValue(source.profileId);
        entry["kiki_layout"] = stringValue(source.kikiLayout);
        entry["synced_at"] = stringValue(source.syncedAt);
        core::Value::Array missing;
        std::vector<std::string> keys;
        for (const auto &art : source.artwork)
            if (art.relative.empty()) keys.push_back(art.key);
        std::sort(keys.begin(), keys.end());
        for (const std::string &key : keys) missing.push_back(stringValue(key));
        entry["missing_artwork"] = core::Value(std::move(missing));
        bundles.push_back(core::Value(std::move(entry)));
    }
    core::Value::Object session;
    session["read_only"] = boolValue(readOnly());
    session["bundles_root"] = stringValue(
        writeRoot_.empty() ? std::string("the built-in bundles")
                           : fs::path(writeRoot_).string());
    session["bundles"] = core::Value(std::move(bundles));
    return core::encode(core::Value(std::move(session)));
}

std::optional<std::string> Store::bundleJson(const std::string &model) const {
    Source source;
    if (!readSource(*provider_, model, &source)) return std::nullopt;
    std::string layoutBytes;
    if (!provider_->read(model, "layout.json", &layoutBytes)) return std::nullopt;
    core::Value layout;
    if (!core::parse(layoutBytes, &layout, nullptr, 4u * 1024 * 1024))
        return std::nullopt;

    // Inventory (device names). A missing or unreadable file is reported but
    // does not fail the payload.
    std::string inventoryError;
    core::Value inventory;
    std::string inventoryBytes;
    if (!provider_->read(model, "inventory.json", &inventoryBytes) ||
        !core::parse(inventoryBytes, &inventory, nullptr, 8u * 1024 * 1024)) {
        inventoryError = "the bundle's device names could not be read; sync "
                         "the model from Kiki again";
    }
    // Address maps use the unique wire address as the editor's id. Firmware
    // service maps instead retain their manual ids; in both forms "manual"
    // remains the runtime lookup and "address" keeps the reviewed wiring.
    const bool addressKeys = source.deviceKeys != "manual";
    auto keyedForLayout = [addressKeys](const core::Value &row) -> core::Value {
        if (!row.isObject()) return row;
        core::Value::Object out;
        std::string address, manual;
        if (const core::Value *v = row.find("address"); v && v->isString())
            address = v->string();
        if (const core::Value *v = row.find("id"); v && v->isString())
            manual = v->string();
        for (const auto &field : row.object()) out[field.first] = field.second;
        out["id"] = stringValue(addressKeys && !address.empty() ? address : manual);
        out["manual"] = stringValue(manual);
        out["address"] = stringValue(address);
        return core::Value(std::move(out));
    };
    auto classRows = [&](const char *name) -> core::Value::Array {
        const core::Value *v = inventory.isObject() ? inventory.find(name) : nullptr;
        core::Value::Array rows;
        if (v && v->isArray())
            for (const core::Value &row : v->array())
                rows.push_back(keyedForLayout(row));
        return rows;
    };
    core::Value::Object catalog;
    catalog["lamps"] = core::Value(classRows("lamps"));
    catalog["switches"] = core::Value(classRows("switches"));
    core::Value::Array drivers = classRows("drivers");
    core::Value::Array servos, motors;
    for (const core::Value &row : drivers) {
        const core::Value *kind = row.isObject() ? row.find("kind") : nullptr;
        if (kind && kind->isString() && kind->string() == "SERVO") servos.push_back(row);
        if (kind && kind->isString() && kind->string() == "MOTOR") motors.push_back(row);
    }
    catalog["drivers"] = core::Value(drivers);
    catalog["servos"] = core::Value(std::move(servos));
    catalog["motors"] = core::Value(std::move(motors));

    // Overlays with artwork resolution.
    core::Value::Array overlays;
    core::Value::Array missing;
    std::vector<std::string> missingKeys;
    for (const auto &art : source.artwork)
        if (art.relative.empty()) missingKeys.push_back(art.key);
    std::sort(missingKeys.begin(), missingKeys.end());
    for (const std::string &key : missingKeys) missing.push_back(stringValue(key));

    const core::Value *overlaysV = layout.find("overlays");
    int index = 0;
    if (overlaysV && overlaysV->isArray()) {
        for (const core::Value &overlay : overlaysV->array()) {
            std::string image;
            if (const core::Value *v = overlay.find("image"); v && v->isString())
                image = v->string();
            const auto *art = source.artworkFor(imageKey(image));
            const bool hasArtwork = art && art->size.has_value();
            const int width = hasArtwork ? art->size->first : 0;
            const int height = hasArtwork ? art->size->second : 0;
            core::Value::Object devices;
            if (const core::Value *d = overlay.find("devices"); d && d->isObject()) {
                for (const auto &section : d->object()) {
                    if (!isSection(section.first) || !section.second.isObject())
                        continue;
                    core::Value::Object placed;
                    for (const auto &device : section.second.object())
                        placed[device.first] = device.second;
                    devices[section.first] = core::Value(std::move(placed));
                }
            }
            core::Value::Object view;
            view["index"] = numberFromToken(std::to_string(index));
            view["image"] = stringValue(image);
            view["label"] = stringValue(label(image));
            view["artwork"] = boolValue(hasArtwork);
            const auto *drawing = source.drawings.find(image);
            view["manual_drawing"] = boolValue(drawing != nullptr);
            // Retain the calibrated aspect ratio even on the offline grid.
            for (const auto *key : {"width", "height"}) {
                const auto *dimension = drawing ? drawing->find(key) : nullptr;
                view[key] = hasArtwork ? numberFromToken(std::to_string(
                    std::string_view(key) == "width" ? width : height)) :
                    (dimension && dimension->isNumber() ? *dimension : core::Value());
            }
            view["devices"] = core::Value(std::move(devices));
            overlays.push_back(core::Value(std::move(view)));
            ++index;
        }
    }

    core::Value::Object payload;
    payload["game_id"] = stringValue(model);
    payload["platform"] = stringValue(source.platform);
    payload["profile_id"] = stringValue(source.profileId);
    payload["kiki_layout"] = stringValue(source.kikiLayout);
    payload["synced_at"] = stringValue(source.syncedAt);
    payload["layout_path"] = stringValue(
        writeRoot_.empty()
            ? ("the built-in " + model + " bundle")
            : (fs::path(writeRootFor(model)) / fs::path(model) / "layout.json").string());
    payload["inventory"] = core::Value(std::move(catalog));
    payload["overlays"] = core::Value(std::move(overlays));
    payload["inventory_error"] = stringValue(inventoryError);
    payload["missing_artwork"] = core::Value(std::move(missing));
    return core::encode(core::Value(std::move(payload)));
}

std::optional<std::string> Store::artworkBytes(const std::string &model,
                                               int overlayIndex) const {
    std::string layoutBytes;
    if (!provider_->read(model, "layout.json", &layoutBytes)) return std::nullopt;
    core::Value layout;
    if (!core::parse(layoutBytes, &layout, nullptr, 4u * 1024 * 1024))
        return std::nullopt;
    const core::Value *overlays = layout.find("overlays");
    if (!overlays || !overlays->isArray() || overlayIndex < 0 ||
        size_t(overlayIndex) >= overlays->array().size())
        return std::nullopt;
    const core::Value &overlay = overlays->array()[size_t(overlayIndex)];
    std::string image;
    if (const core::Value *v = overlay.find("image"); v && v->isString())
        image = v->string();
    Source source;
    if (!readSource(*provider_, model, &source, false)) return std::nullopt;
    const auto *art = source.artworkFor(imageKey(image));
    if (!art || art->relative.empty()) return std::nullopt;
    std::string bytes;
    if (!provider_->read(model, "artwork/" + art->relative, &bytes)) return std::nullopt;
    return bytes;
}

namespace {

// A single [x, y] point as a formatted layout array.
lj::Value onePoint(const lj::Value &point) {
    double x = 0.0, y = 0.0;
    if (point.isArray() && point.items.size() >= 2) {
        x = std::strtod(point.items[0].number.c_str(), nullptr);
        y = std::strtod(point.items[1].number.c_str(), nullptr);
    }
    lj::Value position = lj::Value::makeArray();
    position.items.push_back(lj::Value::makeNumberToken(lj::positionToken(x)));
    position.items.push_back(lj::Value::makeNumberToken(lj::positionToken(y)));
    return position;
}

// One incoming edit's position, as the layout file stores it. A device placed
// once keeps the single [x, y] form, byte-identical to Kiki; a device placed
// in several spots becomes a list of points [[x, y], ...].
lj::Value formatPosition(const lj::Value &incoming) {
    const bool multiple = incoming.isArray() && !incoming.items.empty() &&
                          incoming.items[0].isArray();
    if (!multiple) return onePoint(incoming);
    lj::Value points = lj::Value::makeArray();
    for (const lj::Value &point : incoming.items)
        if (point.isArray()) points.items.push_back(onePoint(point));
    if (points.items.size() == 1) return std::move(points.items[0]);
    return points;
}

// Rebuild one overlay's devices from the incoming edit, preserving the
// on-disk section and device-id order and appending genuinely new devices.
lj::Value mergeDevices(const lj::Value &existing, const lj::Value &incoming) {
    lj::Value devices = lj::Value::makeObject();
    std::vector<std::string> sectionOrder;
    if (existing.isObject())
        for (const auto &m : existing.members)
            if (isSection(m.first)) sectionOrder.push_back(m.first);
    if (incoming.isObject())
        for (const auto &m : incoming.members)
            if (isSection(m.first) &&
                std::find(sectionOrder.begin(), sectionOrder.end(), m.first) ==
                    sectionOrder.end())
                sectionOrder.push_back(m.first);
    for (const std::string &section : sectionOrder) {
        const lj::Value *edited = incoming.isObject() ? incoming.find(section) : nullptr;
        const lj::Value *had = existing.isObject() ? existing.find(section) : nullptr;
        lj::Value merged = lj::Value::makeObject();
        if (had && had->isObject() && edited && edited->isObject())
            for (const auto &device : had->members)
                if (const lj::Value *pos = edited->find(device.first))
                    merged.members.emplace_back(device.first, formatPosition(*pos));
        if (edited && edited->isObject())
            for (const auto &device : edited->members)
                if (!merged.find(device.first))
                    merged.members.emplace_back(device.first,
                                                formatPosition(device.second));
        if (!merged.members.empty()) devices.set(section, std::move(merged));
    }
    return devices;
}

}  // namespace

std::wstring Store::writeRootFor(const std::string &model) const {
    std::string source;
    if (!localBundleRoot_.empty() && DirectoryProvider(localBundleRoot_).read(model, "source.json", &source))
        return localBundleRoot_;
    return writeRoot_;
}

SaveResult Store::save(const std::string &model, const std::string &requestBody) {
    SaveResult result;
    if (readOnly()) {
        result.error = "this Gadget cannot write bundle files";
        return result;
    }
    std::string original;
    if (!provider_->read(model, "layout.json", &original)) {
        result.error = "the bundle layout for " + model + " was not found";
        return result;
    }
    lj::Value request;
    std::string parseError;
    if (!lj::parse(requestBody, &request, &parseError)) {
        result.error = "the save request was not valid JSON: " + parseError;
        return result;
    }
    lj::Value document;
    if (!lj::parse(original, &document, &parseError)) {
        result.error = "the bundle layout is malformed: " + parseError;
        return result;
    }
    lj::Value *overlays = document.find("overlays");
    if (!overlays || !overlays->isArray()) {
        result.error = "the bundle layout has no overlays";
        return result;
    }
    const lj::Value *requestOverlays = request.find("overlays");
    if (requestOverlays && requestOverlays->isArray()) {
        for (const lj::Value &edit : requestOverlays->items) {
            const lj::Value *indexV = edit.find("index");
            if (!indexV) continue;
            const int index = std::atoi(indexV->number.c_str());
            if (index < 0 || size_t(index) >= overlays->items.size()) continue;
            const lj::Value *incoming = edit.find("devices");
            lj::Value &overlay = overlays->items[size_t(index)];
            const lj::Value *existing = overlay.find("devices");
            static const lj::Value empty = lj::Value::makeObject();
            overlay.set("devices",
                        mergeDevices(existing ? *existing : empty,
                                     incoming ? *incoming : empty));
        }
    }

    std::string text = lj::serialize(document);
    // Restore the original file's line-ending style and trailing newline so
    // an unchanged save is byte-identical and a copy into Kiki is clean.
    const bool crlf = original.find("\r\n") != std::string::npos;
    const bool trailingNewline = !original.empty() && original.back() == '\n';
    if (crlf) {
        std::string converted;
        converted.reserve(text.size() + 64);
        for (char c : text) {
            if (c == '\n') converted.push_back('\r');
            converted.push_back(c);
        }
        text.swap(converted);
    }
    if (trailingNewline) text.append(crlf ? "\r\n" : "\n");

    if (text == original) {
        result.ok = true;
        result.changed = false;
        return result;
    }
    fs::path target = fs::path(writeRootFor(model)) / fs::path(model) / "layout.json";
    std::error_code failure;
    fs::create_directories(target.parent_path(), failure);
    fs::path temporary = target;
    temporary += ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) {
            result.error = "could not open the bundle file for writing";
            return result;
        }
        out.write(text.data(), std::streamsize(text.size()));
    }
    fs::rename(temporary, target, failure);
    if (failure) {
        fs::remove(temporary, failure);
        result.error = "could not replace the bundle file";
        return result;
    }
    result.ok = true;
    result.changed = true;
    result.writtenPath = target.wstring();
    return result;
}

}  // namespace kiki::native::playfield_bundles
