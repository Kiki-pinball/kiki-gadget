#include "SidxIdentity.h"
#include <kiki/kiki_game_formats.h>

#include <algorithm>
#include <cctype>
#include <vector>

namespace kiki::native::package {
namespace {

std::string_view sidxStem(std::string_view fileName) {
    constexpr std::string_view suffix = ".sidx";
    if (fileName.size() < suffix.size()) return fileName;
    const std::string_view tail =
        fileName.substr(fileName.size() - suffix.size());
    const bool suffixed = std::equal(
        tail.begin(), tail.end(), suffix.begin(), [](char left, char right) {
            return std::tolower(static_cast<unsigned char>(left)) == right;
        });
    return suffixed ? fileName.substr(0, fileName.size() - suffix.size())
                    : fileName;
}

}  // namespace

bool splitSidxFileName(std::string_view fileName, std::string *gameId,
                       std::string *versionSlug) {
    if (gameId) gameId->clear();
    if (versionSlug) versionSlug->clear();
    const std::string_view stem = sidxStem(fileName);
    const size_t dash = stem.find_last_of('-');
    if (dash == std::string_view::npos) return false;
    if (gameId) gameId->assign(stem.substr(0, dash));
    if (versionSlug) versionSlug->assign(stem.substr(dash + 1));
    return true;
}

namespace {

// Splits "a<sep>b<sep>c" into numeric tokens; false when a token is empty or
// not all digits. Tokens keep their spelling so zero padding is preserved.
bool splitNumericParts(std::string_view value, char separator,
                       std::vector<std::string> *parts) {
    parts->clear();
    size_t start = 0;
    while (start <= value.size()) {
        const size_t end = value.find(separator, start);
        const std::string token(value.substr(
            start, end == std::string_view::npos ? value.size() - start
                                                 : end - start));
        if (token.empty() || !std::all_of(token.begin(), token.end(),
                [](unsigned char c) { return std::isdigit(c) != 0; }))
            return false;
        parts->push_back(token);
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return true;
}

bool numericValues(const std::vector<std::string> &parts,
                   std::vector<unsigned> *values) {
    values->clear();
    for (const std::string &token : parts) {
        try { values->push_back(static_cast<unsigned>(std::stoul(token))); }
        catch (...) { return false; }
    }
    return true;
}

}  // namespace

bool sidxVersionsMatch(std::string_view slug, std::string_view dottedVersion) {
    std::vector<std::string> slugParts, packageParts;
    std::vector<unsigned> filename, package;
    if (!splitNumericParts(slug, '_', &slugParts) ||
        !splitNumericParts(dottedVersion, '.', &packageParts) ||
        slugParts.empty() || slugParts.size() > 3 || packageParts.size() != 3 ||
        !numericValues(slugParts, &filename) ||
        !numericValues(packageParts, &package))
        return false;
    filename.resize(3, 0);
    return filename == package;
}

std::string dottedVersionFromSlug(std::string_view slug) {
    std::vector<std::string> parts;
    if (!splitNumericParts(slug, '_', &parts) || parts.empty() ||
        parts.size() > 3)
        return std::string();
    parts.resize(3, "0");
    return parts[0] + "." + parts[1] + "." + parts[2];
}

bool dottedVersionsMatch(std::string_view left, std::string_view right) {
    std::vector<std::string> leftParts, rightParts;
    std::vector<unsigned> leftValues, rightValues;
    return splitNumericParts(left, '.', &leftParts) &&
        splitNumericParts(right, '.', &rightParts) &&
        leftParts.size() == 3 && rightParts.size() == 3 &&
        numericValues(leftParts, &leftValues) &&
        numericValues(rightParts, &rightValues) && leftValues == rightValues;
}

bool selectGameIndex(const std::vector<std::string> &names, std::string *selected,
                     std::string *reason) {
    selected->clear();
    reason->clear();
    std::string alias;
    for (const auto &name : names) {
        if (name.size() <= 5 || sidxStem(name).size() == name.size()) continue;
        auto &slot = splitSidxFileName(name, nullptr, nullptr) ? *selected : alias;
        if (!slot.empty()) {
            *reason = "Found multiple game indexes (" + slot + " and " + name +
                      "). Select an image containing one game version.";
            return false;
        }
        slot = name;
    }
    if (selected->empty()) *selected = alias;
    else if (!alias.empty()) {
        std::string id;
        splitSidxFileName(*selected, &id, nullptr);
        if (id != sidxStem(alias)) {
            *reason = "Conflicting game indexes: " + *selected + " and " + alias +
                      ". Select the original SD image for one game.";
            return false;
        }
    }
    if (!selected->empty()) return true;
    *reason = "Cannot determine the game version. No .sidx metadata was found in "
              "spk/index. Select the complete Stern SD image.";
    return false;
}

static bool safeId(std::string_view value) {
    return !value.empty() && std::all_of(value.begin(), value.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '_' || c == '-';
    });
}

static std::string indexDirectory(const std::string &gameId) {
    const auto *machine = kiki::spike2::machineFor(gameId);
    return machine ? machine->directory : gameId;
}

SidxIdentity versionedIndexHint(std::string_view fileName, std::string *gameDirectory) {
    SidxIdentity hint;
    if (!splitSidxFileName(fileName, &hint.gameId, &hint.versionSlug) || !safeId(hint.gameId))
        return {};
    hint.version = dottedVersionFromSlug(hint.versionSlug);
    if (hint.version.empty()) return {};
    *gameDirectory = indexDirectory(hint.gameId);
    hint.valid = true;
    return hint;
}

SidxIdentity resolveSidxIdentity(std::string_view fileName,
                                 const SidxHeader &header, std::string *reason) {
    if (reason) reason->clear();
    SidxIdentity identity;
    identity.version = header.version;
    const auto fail = [&](const std::string &message) {
        if (reason) *reason = std::string(fileName) + ": " + message +
                              " Select the original SD image for this game.";
        return identity;
    };
    if (header.packageType != "GAME" || !safeId(header.name))
        return fail("Missing or invalid game name in the package header.");
    if (splitSidxFileName(fileName, &identity.gameId, &identity.versionSlug)) {
        if (!safeId(identity.gameId))
            return fail("The index filename has no usable game ID.");
        if (identity.gameId != header.name && indexDirectory(identity.gameId) != header.name)
            return fail("The index names a different game from the header (" + header.name + ").");
        if (!sidxVersionsMatch(identity.versionSlug, header.version))
            return fail("The version conflicts with the package header (" + header.version + ").");
        identity.version = dottedVersionFromSlug(identity.versionSlug);
    } else {
        if (sidxStem(fileName) != header.name ||
            std::count(header.version.begin(), header.version.end(), '.') != 2)
            return fail("The unversioned index does not identify " + header.name +
                        " " + header.version + ".");
        identity.gameId = header.name;
        // A byte-valued minor version loses the leading zero used by profiles.
        const auto minor = identity.version.find('.') + 1;
        if (identity.version.find('.', minor) == minor + 1)
            identity.version.insert(minor, 1, '0');
        identity.versionSlug = identity.version;
        std::replace(identity.versionSlug.begin(), identity.versionSlug.end(), '.', '_');
    }
    identity.valid = true;
    return identity;
}

}  // namespace kiki::native::package
