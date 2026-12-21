#include "PlayfieldLayout.h"
#include "FirmwareDeviceRecords.h"

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <fstream>
#include <set>
#include <vector>

namespace fs = std::filesystem;

namespace kiki::game_library::playfield {
namespace {

std::wstring lower(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t character) { return std::towlower(character); });
    return value;
}

std::set<std::wstring> words(const std::wstring &value) {
    std::set<std::wstring> result;
    std::wstring word;
    for (wchar_t character : lower(value)) {
        if (std::iswalnum(character)) {
            word += character;
        } else if (!word.empty()) {
            result.insert(word);
            word.clear();
        }
    }
    if (!word.empty()) result.insert(word);
    return result;
}

std::wstring edition(std::wstring value) {
    value = lower(value.substr(0, value.find(L'/')));
    const size_t separator = value.rfind(L'_');
    value = value.substr(separator == std::wstring::npos ? 0 : separator + 1);
    if (value == L"premium") value = L"pre";
    return value == L"le" || value == L"pre" || value == L"pro" ||
                   value == L"home" ? value : L"";
}

bool safeRelativePath(const fs::path &path) {
    if (path.empty() || path.is_absolute() || path.has_root_path()) return false;
    for (const fs::path &component : path)
        if (component == L".." || component.wstring().find(L':') != std::wstring::npos)
            return false;
    return true;
}

bool within(const fs::path &root, const fs::path &candidate) {
    auto child = candidate.begin();
    for (const fs::path &component : root) {
        if (child == candidate.end() || component != *child) return false;
        ++child;
    }
    return child != candidate.end();
}

fs::path gameDirectory(const std::wstring &gamePath) {
    if (gamePath.empty()) return {};
    std::error_code failure;
    const fs::path executable = fs::canonical(fs::path(gamePath), failure);
    if (failure || !fs::is_regular_file(executable, failure)) return {};
    return executable.parent_path();
}

fs::path containedFile(const fs::path &root, const fs::path &candidate) {
    std::error_code failure;
    const fs::path resolved = fs::canonical(candidate, failure);
    if (failure || !within(root, resolved) ||
        !fs::is_regular_file(resolved, failure)) return {};
    return resolved;
}

int editionScore(const std::set<std::wstring> &tokens,
                 const std::wstring &selected) {
    std::set<std::wstring> editions;
    for (const auto &token : tokens) {
        const auto value = edition(token);
        if (!value.empty()) editions.insert(value);
    }
    if (editions.empty()) return 1;
    if (editions.count(selected)) return 3;
    // Premium and LE share the premium playfield; Pro and Home are distinct.
    if ((selected == L"le" && editions.count(L"pre")) ||
        (selected == L"pre" && editions.count(L"le"))) return 2;
    return 0;
}

}  // namespace

std::wstring firmwareArtworkPath(const std::wstring &gamePath,
                                 const std::wstring &gameRelativePath) {
    const fs::path relative(gameRelativePath);
    const fs::path root = gameDirectory(gamePath);
    if (root.empty() || !safeRelativePath(relative)) return {};
    return containedFile(root, root / relative).wstring();
}

std::wstring firmwareImagePath(const std::wstring &gamePath,
                               const std::wstring &profileId,
                               const Layout &layout, std::wstring *error) {
    if (error) error->clear();
    // Coordinates belong to the named overlay. Substituting a different image
    // would make an apparently valid diagram place lamps on the wrong objects.
    if (!layout.overlays.empty() && !layout.overlays.front().image.empty()) {
        const auto image = firmwareArtworkPath(gamePath, layout.overlays.front().image);
        if (image.empty() && error)
            *error = L"The layout's playfield image is missing from the selected ROM.";
        return image;
    }
    const fs::path root = gameDirectory(gamePath);
    if (root.empty()) {
        if (error) *error = L"Select an extracted ROM to find its playfield image.";
        return {};
    }
    const auto selectedEdition = edition(profileId.empty()
        ? root.filename().wstring() : profileId);
    const fs::path images = root / L"assets" / L"nuk" / L"images";
    std::error_code failure;
    std::vector<fs::path> candidates;
    int bestScore = 0;
    // Scan only diagnostic artwork, never the much larger LCD/media tree.
    for (fs::recursive_directory_iterator it(images, failure), end;
         !failure && it != end; it.increment(failure)) {
        if (!it->is_regular_file(failure)) continue;
        const auto extension = lower(it->path().extension().wstring());
        if (extension != L".png" && extension != L".jpg" &&
            extension != L".jpeg" && extension != L".bmp") continue;
        const auto tokens = words(it->path().stem().wstring());
        if (!tokens.count(L"playfield") && !tokens.count(L"pf")) continue;
        const int score = editionScore(tokens, selectedEdition);
        if (!score || score < bestScore) continue;
        const auto candidate = containedFile(root, it->path());
        if (candidate.empty()) continue;
        if (score > bestScore) candidates.clear();
        bestScore = score;
        candidates.push_back(candidate);
    }
    if (failure && failure != std::errc::no_such_file_or_directory) {
        if (error) *error = L"Could not read the selected ROM's playfield artwork.";
        return {};
    }
    if (candidates.size() == 1) return candidates.front().wstring();
    if (error) {
        *error = candidates.empty()
            ? L"No playfield image found in the selected ROM. Choose an image in Light Reference."
            : L"Several playfield images match this edition. Choose an image in Light Reference.";
    }
    return {};
}

bool loadFirmwareForGame(const std::wstring &gamePath,
                         const std::wstring &profileId,
                         const std::vector<FirmwareLamp> &lamps, Layout *layout) {
    if (!layout || lamps.empty()) return false;
    auto primary = firmwareImagePath(gamePath, profileId, {});
    const auto records = firmwareLampRecords(gamePath);
    if (records.empty()) return false;
    const fs::path root = gameDirectory(gamePath);
    // Matrix-group numbering varies between firmware generations. Join the
    // firmware name and bank position to the runtime's reviewed inventory rather
    // than assuming a group number is a physical node. Duplicate names at the
    // same position are ambiguous and remain unplaced.
    using LampKey = std::pair<std::wstring, int>;
    std::map<LampKey, std::wstring> inventory;
    std::set<LampKey> ambiguous;
    std::map<LampKey, int> firmwareGroups;
    for (const auto &record : records) {
        const auto key = std::make_pair(lower(record.name), record.index);
        const auto [found, inserted] = firmwareGroups.emplace(key, record.matrixGroup);
        if (!inserted && found->second != record.matrixGroup) ambiguous.insert(key);
    }
    for (const auto &lamp : lamps) {
        const auto key = std::make_pair(lower(lamp.name), lamp.index);
        if (lamp.manualId.empty() || lamp.name.empty() || lamp.slot < 0 || lamp.index < 0) continue;
        const auto found = inventory.find(key);
        if (found != inventory.end()) ambiguous.insert(key);
        inventory[key] = lamp.manualId;
    }
    std::map<std::wstring, std::wstring> images;
    std::map<std::wstring, Overlay> overlays;
    std::map<std::wstring, std::pair<unsigned, unsigned>> sizes;
    std::set<std::pair<std::wstring, std::wstring>> conflicts;
    for (const auto &record : records) {
        const auto key = std::make_pair(lower(record.name), record.index);
        const auto lamp = inventory.find(key);
        if (lamp == inventory.end() || ambiguous.count(key)) continue;
        auto image = images.find(record.imageLabel);
        if (image == images.end()) {
            std::wstring path;
            if (record.imageLabel == L"playfield") {
                path = primary;
            } else {
                fs::path relative(record.imageLabel);
                if (relative.extension().empty()) relative += L".png";
                path = firmwareArtworkPath(gamePath,
                    (fs::path(L"assets/nuk/images") / relative).wstring());
                // Bare labels refer to an image stem. Require exactly one match.
                if (path.empty() && safeRelativePath(relative) && !relative.has_parent_path()) {
                    std::error_code failure;
                    const auto assets = root / L"assets/nuk/images";
                    for (fs::recursive_directory_iterator it(assets, failure), end;
                         !failure && it != end; it.increment(failure)) {
                        if (it->path().filename() != relative) continue;
                        const auto candidate = containedFile(root, it->path()).wstring();
                        if (candidate.empty()) continue;
                        if (!path.empty()) { path.clear(); break; }
                        path = candidate;
                    }
                    if (failure) path.clear();
                }
            }
            image = images.emplace(record.imageLabel, path).first;
        }
        const auto &path = image->second;
        if (path.empty()) continue;
        auto size = sizes.find(path);
        if (size == sizes.end()) {
            // Service coordinates are PNG pixel coordinates, not percentages.
            // Read only IHDR here; the host image loader validates/render-decodes it.
            unsigned char header[24]{};
            std::ifstream stream(fs::path(path), std::ios::binary);
            unsigned width = 0, height = 0;
            const unsigned char signature[]{137, 80, 78, 71, 13, 10, 26, 10,
                                            0, 0, 0, 13, 73, 72, 68, 82};
            if (stream.read(reinterpret_cast<char *>(header), sizeof(header)) &&
                std::equal(std::begin(signature), std::end(signature), header)) {
                for (int i = 0; i < 4; ++i) {
                    width = (width << 8) | header[16 + i];
                    height = (height << 8) | header[20 + i];
                }
            }
            size = sizes.emplace(path, std::make_pair(width, height)).first;
        }
        const auto [width, height] = size->second;
        if (!width || !height || record.x > width || record.y > height) continue;
        const Point point{double(record.x) / width, double(record.y) / height};
        auto &overlay = overlays[path];
        overlay.image = fs::path(path).lexically_relative(root).generic_wstring();
        const auto existing = overlay.lamps.find(lamp->second);
        if (existing != overlay.lamps.end() &&
            (existing->second.x != point.x || existing->second.y != point.y))
            conflicts.emplace(path, lamp->second);
        overlay.lamps[lamp->second] = point;
    }
    for (const auto &[path, lamp] : conflicts) overlays[path].lamps.erase(lamp);
    // A concrete service-menu reference is stronger evidence than a filename
    // guess. Among referenced non-cabinet surfaces, use the uniquely largest
    // lamp overlay (the same primary ordering as the profile extraction tool).
    if (overlays.find(primary) == overlays.end()) {
        size_t most = 0;
        bool tied = false;
        for (const auto &[path, overlay] : overlays) {
            const auto label = lower(overlay.image);
            if (label.find(L"system/") != std::wstring::npos ||
                label.find(L"topper") != std::wstring::npos ||
                label.find(L"cabinet") != std::wstring::npos ||
                label.find(L"speaker") != std::wstring::npos) continue;
            const auto tokens = words(fs::path(path).stem().wstring());
            if (!editionScore(tokens, edition(profileId))) continue;
            if (overlay.lamps.size() > most) {
                most = overlay.lamps.size(); primary = path; tied = false;
            } else if (overlay.lamps.size() == most) tied = true;
        }
        if (!most || tied) return false;
    }
    // Keep verified non-lamp sections on the exact same image when refreshing
    // a baseline. Saving Light Reference must not discard switch/mechanism maps.
    for (const auto &baseline : layout->overlays) {
        const auto path = firmwareArtworkPath(gamePath, baseline.image);
        if (path.empty()) continue;
        auto found = overlays.find(path);
        if (found == overlays.end()) {
            overlays.emplace(path, baseline);
        } else {
            found->second.switches = baseline.switches;
            found->second.drivers = baseline.drivers;
            found->second.servos = baseline.servos;
            found->second.motors = baseline.motors;
        }
    }
    const auto main = overlays.find(primary);
    if (main == overlays.end() || main->second.lamps.empty()) return false;
    Layout result;
    result.lamps = main->second.lamps;
    result.switches = main->second.switches;
    result.drivers = main->second.drivers;
    result.servos = main->second.servos;
    result.motors = main->second.motors;
    result.overlays.push_back(std::move(main->second));
    for (auto &[path, overlay] : overlays)
        if (path != primary)
            result.overlays.push_back(std::move(overlay));
    *layout = std::move(result);
    return true;
}

int topperOverlayIndex(const Layout &layout) {
    for (size_t index = 0; index < layout.overlays.size(); ++index) {
        if (lower(layout.overlays[index].image).find(L"topper") != std::wstring::npos)
            return static_cast<int>(index);
    }
    return -1;
}

int expressionOverlayIndex(const Layout &layout) {
    // The firmware labels its speaker-light test image
    // "System/TestMode/spike_<n>_speaker_panel..." on every LE that carries
    // speaker rings; a cabinet-rail surface is expected to say "expression".
    for (size_t index = 0; index < layout.overlays.size(); ++index) {
        const std::wstring image = lower(layout.overlays[index].image);
        if (image.find(L"speaker_panel") != std::wstring::npos ||
            image.find(L"expression") != std::wstring::npos)
            return static_cast<int>(index);
    }
    return -1;
}

}  // namespace kiki::game_library::playfield
