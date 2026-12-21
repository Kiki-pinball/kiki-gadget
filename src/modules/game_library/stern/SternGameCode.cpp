#include "SternGameCode.h"
#include "../../game_import/images/CardSupport.h"

#include "SternGameCodeData.h"

#include <algorithm>
#include <cwctype>

namespace kiki::native::stern {
namespace {

bool equalsIgnoringCase(std::wstring_view left, std::wstring_view right) {
    return left.size() == right.size() &&
           std::equal(left.begin(), left.end(), right.begin(),
                      [](wchar_t a, wchar_t b) {
                          return std::towlower(a) == std::towlower(b);
                      });
}

bool endsWithIgnoringCase(std::wstring_view value, std::wstring_view suffix) {
    return value.size() >= suffix.size() &&
           equalsIgnoringCase(value.substr(value.size() - suffix.size()),
                              suffix);
}

// Several catalog entries share one download (Premium and LE ship the same
// image); prefer the entry whose edition the profile id itself names.
std::wstring_view preferredEdition(std::wstring_view profileId) {
    const std::wstring_view game =
        profileId.substr(0, profileId.find(L'/'));
    if (endsWithIgnoringCase(game, L"_LE")) return L"LE";
    if (endsWithIgnoringCase(game, L"_PRO")) return L"Pro";
    return {};
}

}  // namespace

const std::vector<SdImage> &sdImageCatalog() {
    static const std::vector<SdImage> images = [] {
        std::vector<SdImage> rows;
        rows.reserve(data::kSdImageRowCount);
        for (std::size_t i = 0; i < data::kSdImageRowCount; ++i) {
            const data::SdImageRow &row = data::kSdImageRows[i];
            const auto platform = std::wstring_view(row.platform);
            if (row.secure ? !card::hasReader || platform != card::additional.label
                           : platform != L"spike2")
                continue;
            rows.push_back({row.gameId, row.version, row.platform, row.edition,
                            row.title, row.profileId, row.url, row.bytes,
                            row.sha1Hex, row.secure, row.sizeLabel,
                            row.driveFileId, row.packageFileName,
                            row.packageDriveFileId, row.packageBytes, row.packageSha256});
        }
        return rows;
    }();
    return images;
}

std::wstring_view sdImagePlatform(bool secure) {
    if (secure) return {};
    const auto platformFor = [](bool encrypted) -> std::wstring_view {
        std::wstring_view platform;
        for (const auto &image : sdImageCatalog()) {
            if (image.secure != encrypted) continue;
            if (image.platform.empty() || (!platform.empty() && platform != image.platform))
                return {};
            platform = image.platform;
        }
        return platform;
    };
    static const auto openPlatform = platformFor(false);
    static const auto securePlatform = platformFor(true);
    return secure ? securePlatform : openPlatform;
}

bool supportsSdImage(std::wstring_view platform, bool secure) {
    return !platform.empty() && platform == sdImagePlatform(secure);
}

const std::vector<ManualLink> &manualCatalog() {
    static const std::vector<ManualLink> manuals = [] {
        std::vector<ManualLink> rows;
        rows.reserve(data::kManualLinkRowCount);
        for (std::size_t i = 0; i < data::kManualLinkRowCount; ++i) {
            const data::ManualLinkRow &row = data::kManualLinkRows[i];
            rows.push_back({row.title, row.edition, row.url, row.bytes,
                            row.sha256Hex});
        }
        return rows;
    }();
    return manuals;
}

std::wstring_view catalogCapturedUtc() { return data::kCapturedUtc; }

const SdImage *findSdImage(std::wstring_view profileId) {
    if (profileId.empty()) return nullptr;
    const std::wstring_view edition = preferredEdition(profileId);
    const SdImage *fallback = nullptr;
    for (const SdImage &image : sdImageCatalog()) {
        if (!equalsIgnoringCase(image.profileId, profileId)) continue;
        if (image.edition == edition) return &image;
        if (!fallback) fallback = &image;
    }
    return fallback;
}

std::wstring imageGameDirectory(const SdImage &image) {
    const auto slash = image.url.find_last_of(L'/');
    const auto name = slash == std::wstring::npos
        ? image.url : image.url.substr(slash + 1);
    const auto dash = name.find(L'-');
    auto result = dash == std::wstring::npos || !dash
        ? image.gameId : name.substr(0, dash);
    for (auto &character : result) {
        character = static_cast<wchar_t>(std::towlower(character));
        if (character == L'é') character = L'e';
    }
    return result;
}

bool isSpike1Profile(std::wstring_view profileId) {
    auto game = std::wstring(profileId.substr(0, profileId.find(L'/')));
    if (endsWithIgnoringCase(game, L"_PRE")) game.replace(game.size() - 4, 4, L"_LE");
    // Recognize old profile keys only to keep them out of Kiki launch and playtest offers.
    // They no longer have release, image or manual entries in the catalog.
    if (equalsIgnoringCase(game, L"GHOSTBUSTERS") || equalsIgnoringCase(game, L"GHOSTBUSTERS_LE"))
        return true;
    for (std::size_t i = 0; i < data::kSdImageRowCount; ++i) {
        const auto &row = data::kSdImageRows[i];
        if (std::wstring_view(row.platform) == L"spike1" &&
            equalsIgnoringCase(game, row.gameId)) return true;
    }
    return false;
}

std::vector<const SdImage *> sdImagesForGame(std::wstring_view gameId) {
    std::vector<const SdImage *> matches;
    for (const SdImage &image : sdImageCatalog())
        if (equalsIgnoringCase(image.gameId, gameId)) matches.push_back(&image);
    return matches;
}

const ManualLink *findManual(std::wstring_view title,
                             std::wstring_view edition) {
    const auto find = [&](std::wstring_view wanted) -> const ManualLink * {
        for (const ManualLink &manual : manualCatalog())
            if (equalsIgnoringCase(manual.title, title) &&
                (wanted.empty() || manual.edition == wanted))
                return &manual;
        return nullptr;
    };
    if (const ManualLink *exact = find(edition)) return exact;
    if (edition == L"LE")
        if (const ManualLink *premium = find(L"Pre")) return premium;
    return find({});
}

}  // namespace kiki::native::stern
