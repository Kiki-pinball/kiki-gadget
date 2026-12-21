#include "PlayfieldLayoutSerialization.h"

#include "core/Json.h"
#include "platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <cmath>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace fs = std::filesystem;

namespace kiki::game_library::playfield {
namespace json = kiki::native::json;
namespace {

std::wstring normalizedKey(const std::string &key) {
    std::wstring result = kiki::native::wide(key);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](wchar_t value) { return std::towupper(value); });
    return result;
}

bool number(const json::Value &value, double *result) {
    if (!value.isNumber()) return false;
    try {
        size_t consumed = 0;
        const double parsed = std::stod(value.numberToken(), &consumed);
        if (consumed != value.numberToken().size() || !std::isfinite(parsed))
            return false;
        *result = parsed;
        return true;
    } catch (...) {
        return false;
    }
}

bool readPoint(const json::Value &point, Point *position) {
    if (!point.isArray() || point.array().size() < 2) return false;
    return number(point.array()[0], &position->x) &&
           number(point.array()[1], &position->y) && position->x >= 0.0 &&
           position->x <= 1.0 && position->y >= 0.0 && position->y <= 1.0;
}

bool readSection(const json::Value *value,
                 std::map<std::wstring, Point> *positions,
                 Placements *placements = nullptr) {
    if (!value) return true;
    if (!value->isObject()) return false;
    for (const auto &[key, item] : value->object()) {
        if (!item.isArray() || item.array().size() < 2) return false;
        // A device may carry a single [x, y] point or, when it is placed in
        // more than one spot, a list of points [[x, y], ...]. The positions
        // map holds one point per id, the first placement; `placements`,
        // when asked for, keeps every spot in file order.
        std::vector<Point> spots;
        if (item.array()[0].isArray()) {
            for (const json::Value &point : item.array()) {
                Point position;
                if (!readPoint(point, &position)) return false;
                spots.push_back(position);
            }
        } else {
            Point position;
            if (!readPoint(item, &position)) return false;
            spots.push_back(position);
        }
        const std::wstring id = normalizedKey(key);
        (*positions)[id] = spots.front();
        if (placements) (*placements)[id] = std::move(spots);
    }
    return true;
}

template <typename DeviceLayout>
bool readDevices(const json::Value *devices, DeviceLayout *layout) {
    return devices && devices->isObject() &&
           readSection(devices->find("lamps"), &layout->lamps,
                       &layout->lampPlacements) &&
           readSection(devices->find("switches"), &layout->switches) &&
           readSection(devices->find("drivers"), &layout->drivers) &&
           readSection(devices->find("servos"), &layout->servos) &&
           readSection(devices->find("motors"), &layout->motors);
}

std::string escaped(const std::wstring &text) {
    std::string result;
    for (const unsigned char value : kiki::native::utf8(text)) {
        switch (value) {
            case '\\': result += "\\\\"; break;
            case '"': result += "\\\""; break;
            case '\b': result += "\\b"; break;
            case '\f': result += "\\f"; break;
            case '\n': result += "\\n"; break;
            case '\r': result += "\\r"; break;
            case '\t': result += "\\t"; break;
            default:
                if (value < 0x20) {
                    char encoded[7]{};
                    std::snprintf(encoded, sizeof(encoded), "\\u%04x", value);
                    result += encoded;
                } else {
                    result.push_back(static_cast<char>(value));
                }
        }
    }
    return result;
}

void writeSection(std::ostream &output, const char *name,
                  const std::map<std::wstring, Point> &positions,
                  int indentation, bool trailingComma) {
    const std::string indent(static_cast<size_t>(indentation), ' ');
    const std::string itemIndent(static_cast<size_t>(indentation + 2), ' ');
    output << indent << "\"" << name << "\": {";
    bool first = true;
    for (const auto &[key, point] : positions) {
        output << (first ? "\n" : ",\n") << itemIndent << "\"" << escaped(key)
               << "\": [" << std::fixed << std::setprecision(6) << point.x
               << ", " << point.y << "]";
        first = false;
    }
    if (!first) output << '\n';
    output << indent << "}" << (trailingComma ? "," : "") << '\n';
}

template <typename DeviceLayout>
void writeDevices(std::ostream &output, const DeviceLayout &layout,
                  int indentation) {
    writeSection(output, "lamps", layout.lamps, indentation, true);
    writeSection(output, "switches", layout.switches, indentation, true);
    writeSection(output, "drivers", layout.drivers, indentation, true);
    writeSection(output, "servos", layout.servos, indentation, true);
    writeSection(output, "motors", layout.motors, indentation, false);
}

}  // namespace

bool loadLayoutText(std::string_view bytes, Layout *layout,
                    std::wstring *error) {
    json::Value root;
    std::string parseError;
    if (!json::parse(bytes, &root, &parseError, 2 * 1024 * 1024) ||
        !root.isObject()) {
        if (error)
            *error = L"Invalid playfield JSON: " + kiki::native::wide(parseError);
        return false;
    }
    Layout parsed;
    if (const json::Value *version = root.find("schema_version")) {
        std::int64_t value = 0;
        if (!version->integer(&value) || value != 1) {
            if (error)
                *error = L"playfield.json uses an unsupported schema_version";
            return false;
        }
    }
    if (const json::Value *image = root.find("image")) {
        if (!image->isString() || image->string() != "playfield.png") {
            if (error) *error = L"The playfield image must be named playfield.png";
            return false;
        }
    }
    if (const json::Value *overlays = root.find("overlays")) {
        if (!overlays->isArray()) {
            if (error) *error = L"playfield.json has an invalid overlays section";
            return false;
        }
        for (const json::Value &value : overlays->array()) {
            if (!value.isObject()) {
                if (error) *error = L"playfield.json has an invalid overlay";
                return false;
            }
            Overlay overlay;
            if (const json::Value *image = value.find("image")) {
                if (!image->isString()) {
                    if (error) *error = L"playfield.json has an invalid overlay image";
                    return false;
                }
                overlay.image = kiki::native::wide(image->string());
            }
            if (!readDevices(value.find("devices"), &overlay)) {
                if (error) *error = L"playfield.json has an invalid overlay devices section";
                return false;
            }
            parsed.overlays.push_back(std::move(overlay));
        }
    }
    const json::Value *devices = root.find("devices");
    if (devices) {
        if (!readDevices(devices, &parsed)) {
            if (error) *error = L"playfield.json has an invalid devices section";
            return false;
        }
    } else if (!parsed.overlays.empty()) {
        const Overlay &primary = parsed.overlays.front();
        parsed.lamps = primary.lamps;
        parsed.lampPlacements = primary.lampPlacements;
        parsed.switches = primary.switches;
        parsed.drivers = primary.drivers;
        parsed.servos = primary.servos;
        parsed.motors = primary.motors;
    } else {
        if (error) *error = L"playfield.json has an invalid devices section";
        return false;
    }
    *layout = std::move(parsed);
    if (error) error->clear();
    return true;
}

bool loadLayoutFile(const std::wstring &path, Layout *layout,
                    std::wstring *error) {
    std::ifstream input(fs::path(path), std::ios::binary);
    if (!input) {
        if (error) *error = L"Cannot open " + path;
        return false;
    }
    const std::string bytes((std::istreambuf_iterator<char>(input)),
                            std::istreambuf_iterator<char>());
    return loadLayoutText(bytes, layout, error);
}

void writeLayoutJson(std::ostream &output, const Layout &layout) {
    output << "{\n  \"schema_version\": 1,\n"
              "  \"image\": \"playfield.png\",\n"
              "  \"devices\": {\n";
    writeDevices(output, layout, 4);
    output << "  }";
    if (!layout.overlays.empty()) {
        std::vector<Overlay> overlays = layout.overlays;
        overlays.front().lamps = layout.lamps;
        overlays.front().switches = layout.switches;
        overlays.front().drivers = layout.drivers;
        overlays.front().servos = layout.servos;
        overlays.front().motors = layout.motors;
        output << ",\n  \"overlays\": [\n";
        for (size_t index = 0; index < overlays.size(); ++index) {
            const Overlay &overlay = overlays[index];
            output << "    {\n      \"image\": \"" << escaped(overlay.image)
                   << "\",\n      \"devices\": {\n";
            writeDevices(output, overlay, 8);
            output << "      }\n    }"
                   << (index + 1 < overlays.size() ? "," : "") << '\n';
        }
        output << "  ]";
    }
    output << "\n}\n";
}

}  // namespace kiki::game_library::playfield
