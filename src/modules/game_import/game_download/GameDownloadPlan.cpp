#include "GameDownloadPlan.h"
#include "../archive/rom_set/RomSet.h"
#include "../../download_accounts/GoogleDriveAccount.h"

#include "../download_source/DownloadSource.h"
#include "../../updates/download/DriveUrls.h"
#include "../../game_library/GameNames.h"

#include <algorithm>
#include <cwctype>
#include <map>

namespace kiki::native::game_download {

bool matchesRequestedRelease(const GameDownloadOffer &image, std::wstring_view gameDirectory,
                             std::wstring_view version) {
    if (gameDirectory.empty() && version.empty()) {
        return true;
    }
    return !gameDirectory.empty() && !version.empty() && image.platform == L"spike2" &&
           imageGameDirectory(image) == gameDirectory && image.version == version;
}

namespace {

constexpr wchar_t kSeparator[] = L" Ã‚Â· ";

std::wstring folded(std::wstring_view value) {
    std::wstring result;
    result.reserve(value.size());
    for (wchar_t character : value) {
        character = static_cast<wchar_t>(std::towlower(character));
        if (character == L'ÃƒÂ©') {
            character = L'e';
        }
        result.push_back(character);
    }
    return result;
}

// The catalog spells editions as Stern's site does; the app's display
// convention (SternReleasePresentation) writes Premium out in full.
std::wstring editionLabel(std::wstring_view edition) {
    if (edition == L"Pre") {
        return L"Premium";
    }
    return std::wstring(edition);
}

int editionRank(std::wstring_view edition) {
    if (edition == L"Pro") {
        return 0;
    }
    if (edition == L"Pre") {
        return 1;
    }
    if (edition == L"LE") {
        return 2;
    }
    // The Beatles' trim ladder, lowest to highest.
    if (edition == L"Gold") {
        return 0;
    }
    if (edition == L"Platinum") {
        return 1;
    }
    if (edition == L"Diamond") {
        return 2;
    }
    return 3;
}

// The release filename identifies the directory found inside the game.
// Resolve SPIKE 2 from the runtime's directory and version. Only a protected
// package can supply a separate profile identity for a renamed directory.
std::wstring installedProfile(const GameDownloadOffer &image, const rom_launch::ProfileInventory &profiles) {
    const auto directory = imageGameDirectory(image);
    const rom_launch::RuntimeProfileCatalogEntry *match = nullptr;
    bool ambiguous = false;
    for (const auto &profile : profiles) {
        if (profile.platform != image.platform || profile.gameVersion != image.version ||
            profile.profileId.empty()) {
            continue;
        }
        if (image.secure && profile.profileId == image.profileId) {
            return profile.profileId;
        }
        if (directory.empty() || folded(profile.gameDirectory) != directory) {
            continue;
        }
        if (match && match->profileId != profile.profileId) {
            ambiguous = true;
        }
        match = &profile;
    }
    if (match && !ambiguous) {
        return match->profileId;
    }
    return std::wstring{};
}

bool contains(const std::vector<std::wstring> &values, const std::wstring &value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}

std::wstring gigabytes(std::uint64_t bytes) {
    return gigabytesText(bytes) + L" GB";
}

// One decimal place, "12.3", in integer arithmetic for the same reason as
// gigabytesText: no locale-dependent separators.
std::wstring megabytesPerSecondText(double bytesPerSecond) {
    double rate;
    if (bytesPerSecond < 0) {
        rate = 0;
    } else {
        rate = bytesPerSecond / 100'000.0 + 0.5;
    }
    const auto tenths = static_cast<std::uint64_t>(rate);
    return std::to_wstring(tenths / 10) + L"." + std::to_wstring(tenths % 10);
}

} // namespace

int compareVersions(std::wstring_view left, std::wstring_view right) {
    std::size_t leftAt = 0;
    std::size_t rightAt = 0;
    while (leftAt < left.size() || rightAt < right.size()) {
        unsigned long long leftValue = 0;
        unsigned long long rightValue = 0;
        while (leftAt < left.size() && std::iswdigit(left[leftAt])) {
            leftValue = leftValue * 10 + (left[leftAt++] - L'0');
        }
        while (rightAt < right.size() && std::iswdigit(right[rightAt])) {
            rightValue = rightValue * 10 + (right[rightAt++] - L'0');
        }
        if (leftValue != rightValue) {
            if (leftValue < rightValue) {
                return -1;
            }
            return 1;
        }
        if (leftAt < left.size()) {
            ++leftAt;
        }
        if (rightAt < right.size()) {
            ++rightAt;
        }
    }
    return 0;
}

bool GameDownloadChoice::coversEdition(std::wstring_view edition) const {
    return std::find(editions.begin(), editions.end(), edition) != editions.end();
}

const std::vector<SystemOffer> &systemOffers() {
    static const auto catalog = [] {
        std::vector<SystemOffer> offers;
        std::sort(offers.begin(), offers.end(),
                  [](const auto &a, const auto &b) { return a.order < b.order; });
        return offers;
    }();
    return catalog;
}

const SystemOffer *systemOffer(const GameDownloadOffer &image) {
    for (const auto &entry : systemOffers()) {
        if (entry.image.platform == image.platform && entry.image.gameId == image.gameId &&
            entry.image.version == image.version) {
            return &entry;
        }
    }
    return nullptr;
}

PlatformFilter platformFor(std::wstring_view platform) {
    if (platform == L"spike2") {
        return PlatformFilter::Spike2;
    }
    if (stern::supportsSdImage(platform, true)) {
        return PlatformFilter::AdditionalCard;
    }
    int index = static_cast<int>(PlatformFilter::FirstSystem);
    for (const auto &offer : systemOffers()) {
        if (offer.image.platform == platform) {
            return static_cast<PlatformFilter>(index);
        }
        ++index;
    }
    return PlatformFilter::All;
}

bool systemFilter(PlatformFilter filter) {
    return filter >= PlatformFilter::FirstSystem;
}

bool driveOnlyFilter(PlatformFilter filter) {
    if (!systemFilter(filter)) {
        return false;
    }
    for (const auto &entry : systemOffers()) {
        if (platformFor(entry.image.platform) == filter && !entry.image.url.empty()) {
            return false;
        }
    }
    return true;
}

bool usesDriveOnlyPackage(const GameDownloadOffer &image) {
    const auto *entry = systemOffer(image);
    return entry && entry->image.url.empty();
}

bool usesIndependentPackage(const GameDownloadOffer &image) {
    return systemOffer(image) != nullptr;
}

std::vector<GameDownloadChoice> independentChoices() {
    std::vector<GameDownloadChoice> choices;
    for (const auto &entry : systemOffers()) {
        std::vector<std::wstring> editions;
        if (!entry.image.edition.empty()) {
            editions.push_back(entry.image.edition);
        }
        choices.push_back(
            {&entry.image, editions, folderDisplayName(entry.image), Support::InstallableSystem});
    }
    return choices;
}

std::vector<GameDownloadChoice> planDownloadChoices(const std::vector<GameDownloadOffer> &catalog,
                                                    const rom_launch::ProfileInventory &profiles) {
    // Group by download URL in first-seen order: Premium and LE (and the
    // Beatles trims) list one shared file.
    std::vector<std::wstring> urls;
    std::map<std::wstring, std::vector<const GameDownloadOffer *>> groups;
    for (const GameDownloadOffer &image : catalog) {
        if (image.url.empty() || !stern::supportsSdImage(image.platform, image.secure)) {
            continue;
        }
        auto [group, inserted] = groups.try_emplace(image.url);
        if (inserted) {
            urls.push_back(image.url);
        }
        group->second.push_back(&image);
    }

    std::vector<GameDownloadChoice> choices;
    choices.reserve(urls.size());
    for (const std::wstring &url : urls) {
        const std::vector<const GameDownloadOffer *> &rows = groups[url];
        GameDownloadChoice choice;
        // Premium and LE use the same file and the LE table folder.
        choice.image = rows.front();
        for (const GameDownloadOffer *row : rows) {
            if (row->edition == L"LE") {
                choice.image = row;
            }
            if (!row->edition.empty() && !contains(choice.editions, row->edition)) {
                choice.editions.push_back(row->edition);
            }
            const auto id = installedProfile(*row, profiles);
            if (!id.empty() && (choice.runtimeProfileId.empty() || row->edition == L"LE")) {
                choice.image = row;
                choice.runtimeProfileId = id;
            }
        }
        std::stable_sort(choice.editions.begin(), choice.editions.end(),
                         [](const std::wstring &left, const std::wstring &right) {
                             return editionRank(left) < editionRank(right);
                         });
        if (usesIndependentPackage(*choice.image)) {
            choice.support = Support::InstallableSystem;
            choice.runtimeProfileId = choice.image->profileId;
        } else if (!choice.runtimeProfileId.empty()) {
            choice.support = Support::Supported;
        } else if (!profiles.empty()) {
            choice.support = Support::NoProfile;
        }

        const bool lePremium = choice.editions.size() == 2 && contains(choice.editions, L"Pre") &&
                               contains(choice.editions, L"LE");
        choice.displayName = choice.image->title;
        if (lePremium) {
            choice.displayName += L" LE/Premium";
        } else {
            for (std::size_t index = 0; index < choice.editions.size(); ++index) {
                const wchar_t *separator;
                if (index == 0) {
                    separator = L" ";
                } else {
                    separator = L"/";
                }
                choice.displayName += (separator) + editionLabel(choice.editions[index]);
            }
        }
        choices.push_back(std::move(choice));
    }

    const auto leadingRank = [](const GameDownloadChoice &choice) {
        if (choice.editions.empty()) {
            return editionRank(L"");
        }
        return editionRank(choice.editions.front());
    };
    std::stable_sort(choices.begin(), choices.end(),
                     [&](const GameDownloadChoice &left, const GameDownloadChoice &right) {
                         const std::wstring leftTitle = folded(left.image->title);
                         const std::wstring rightTitle = folded(right.image->title);
                         if (leftTitle != rightTitle) {
                             return leftTitle < rightTitle;
                         }
                         const int byVersion = compareVersions(left.image->version, right.image->version);
                         if (byVersion != 0) {
                             return byVersion > 0;
                         }
                         return leadingRank(left) < leadingRank(right);
                     });
    return choices;
}

std::vector<GameDownloadChoice> matchingChoices(const std::vector<GameDownloadChoice> &choices,
                                                std::wstring_view titleQuery) {
    std::wstring query = folded(titleQuery);
    const auto notSpace = [](wchar_t character) { return !std::iswspace(character); };
    query.erase(query.begin(), std::find_if(query.begin(), query.end(), notSpace));
    query.erase(std::find_if(query.rbegin(), query.rend(), notSpace).base(), query.end());
    std::vector<GameDownloadChoice> matches;
    for (const GameDownloadChoice &choice : choices) {
        if (query.empty() || folded(choice.image->title).find(query) != std::wstring::npos) {
            matches.push_back(choice);
        }
    }
    return matches;
}

std::vector<GameDownloadChoice> filterChoices(const std::vector<GameDownloadChoice> &choices,
                                              const ChoiceFilter &filter) {
    std::vector<GameDownloadChoice> result = matchingChoices(choices, filter.titleQuery);
    if (filter.platform != PlatformFilter::All) {
        result.erase(std::remove_if(result.begin(), result.end(),
                                    [&](const GameDownloadChoice &choice) {
                                        return !choice.image ||
                                               platformFor(choice.image->platform) != filter.platform;
                                    }),
                     result.end());
    }
    if (filter.edition != EditionFilter::All) {
        const bool pro = filter.edition == EditionFilter::Pro;
        result.erase(std::remove_if(result.begin(), result.end(),
                                    [pro](const GameDownloadChoice &choice) {
                                        if (pro) {
                                            return !choice.coversEdition(L"Pro");
                                        }
                                        return !choice.coversEdition(L"Pre") && !choice.coversEdition(L"LE");
                                    }),
                     result.end());
    }
    return result;
}

bool usesRomSet(const GameDownloadOffer &image) {
    return image.secure && stern::supportsSdImage(image.platform, true);
}

bool romSetAvailable(const GameDownloadOffer &image) {
    return usesRomSet(image) && !image.packageFileName.empty() &&
           image.packageFileName == downloadFileName(image) && !image.packageDriveFileId.empty() &&
           image.packageBytes && image.packageSha256.size() == 64 &&
           std::all_of(image.packageSha256.begin(), image.packageSha256.end(),
                       [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

std::wstring downloadFileName(const GameDownloadOffer &image) {
    if (usesIndependentPackage(image)) {
        return image.packageFileName;
    }
    if (usesRomSet(image)) {
        const auto game = imageGameDirectory(image);
        std::string set;
        if (!rom_set::setNameForGame(std::string(game.begin(), game.end()),
                                     std::string(image.version.begin(), image.version.end()), &set)) {
            return {};
        }
        return std::wstring(set.begin(), set.end()) + L".zip";
    }
    const std::size_t slash = image.url.find_last_of(L'/');
    if (slash == std::wstring::npos) {
        return image.url;
    }
    return image.url.substr(slash + 1);
}

std::wstring downloadFileNameForTransfer(const GameDownloadOffer &image, bool preferKikiDrive) {
    if (usesIndependentPackage(image)) {
        return image.packageFileName;
    }
    if (usesRomSet(image) && preferKikiDrive) {
        return downloadFileName(image);
    }
    const std::size_t slash = image.url.find_last_of(L'/');
    if (slash == std::wstring::npos) {
        return image.url;
    }
    return image.url.substr(slash + 1);
}

std::uint64_t downloadBytesForTransfer(const GameDownloadOffer &image, bool preferKikiDrive) {
    if (usesRomSet(image) && preferKikiDrive) {
        if (romSetAvailable(image)) {
            return image.packageBytes + rom_set::kMemberOverhead;
        }
        return 0;
    }
    return image.bytes;
}

std::wstring downloadsFolder(const std::wstring &libraryRoot) {
    std::wstring result = libraryRoot;
    if (!result.empty() && result.back() != L'\\' && result.back() != L'/') {
        result += L'\\';
    }
    return result + L"downloads";
}

std::wstring downloadDestination(const std::wstring &libraryRoot, const GameDownloadOffer &image) {
    return downloadsFolder(libraryRoot) + L"\\" + downloadFileName(image);
}

std::wstring downloadDestinationForTransfer(const std::wstring &libraryRoot, const GameDownloadOffer &image,
                                            bool preferKikiDrive) {
    return downloadsFolder(libraryRoot) + L"\\" + downloadFileNameForTransfer(image, preferKikiDrive);
}

std::wstring landingLeaf(const GameDownloadOffer &image) {
    std::wstring gameId = image.gameId;
    for (wchar_t &character : gameId) {
        character = static_cast<wchar_t>(std::towlower(character));
    }
    return gameId + L"-" + image.version;
}

std::wstring folderDisplayName(const GameDownloadOffer &image) {
    const auto canonical = game_names::canonical(image.gameId, image.title, image.edition);
    if (!canonical.empty()) {
        return canonical;
    }
    const std::wstring edition = editionLabel(image.edition);
    if (edition.empty()) {
        return image.title;
    }
    return image.title + L" " + edition;
}

std::wstring gigabytesText(std::uint64_t bytes) {
    // Round to tenths in integer arithmetic; formatting doubles would drag
    // locale-dependent decimal separators into a machine-facing string.
    const std::uint64_t tenths = (bytes + 50'000'000ULL) / 100'000'000ULL;
    return std::to_wstring(tenths / 10) + L"." + std::to_wstring(tenths % 10);
}

TransferMethod transferMethod(const GameDownloadOffer &image, bool fromKikiDrive) {
    if (usesDriveOnlyPackage(image)) {
        return TransferMethod::DriveGatewayPackage;
    }
    if (usesIndependentPackage(image)) {
        if (fromKikiDrive) {
            return TransferMethod::DriveGatewayPackage;
        }
        return TransferMethod::PublisherPackage;
    }
    if (!fromKikiDrive) {
        return TransferMethod::SternDirect;
    }
    if (usesRomSet(image)) {
        return TransferMethod::DriveGatewayPackage;
    }
    return TransferMethod::DriveGatewayImage;
}

TransferPlan planTransfer(const GameDownloadOffer &image, bool preferKikiDrive) {
    TransferPlan transfer;
    if (usesDriveOnlyPackage(image)) {
        transfer.fromKikiDrive = true;
        transfer.host = std::wstring(download_source::kDriveHost);
        transfer.sourceName = L"Kiki's Google Drive";
        if (!image.packageDriveFileId.empty() && image.packageBytes && image.packageSha256.size() == 64) {
            transfer.url = drive::downloadUrl(image.packageDriveFileId);
        } else {
            transfer.unavailableReason = L"The game package is not available on Kiki's Drive yet.";
        }
        return transfer;
    }
    if (usesIndependentPackage(image)) {
        transfer.fromKikiDrive = preferKikiDrive;
        if (preferKikiDrive) {
            transfer.host = std::wstring(download_source::kDriveHost);
        } else {
            if (image.url.rfind(L"https://", 0) == 0) {
                transfer.host = image.url.substr(8, image.url.find(L'/', 8) - 8);
            } else {
                transfer.host = L"";
            }
        }
        if (preferKikiDrive) {
            transfer.sourceName = L"Kiki's Google Drive";
        } else {
            transfer.sourceName = systemOffer(image)->publisher;
        }
        if (!preferKikiDrive) {
            transfer.url = image.url;
        } else if (!image.packageDriveFileId.empty()) {
            transfer.url = drive::downloadUrl(image.packageDriveFileId);
        } else {
            transfer.unavailableReason =
                L"No verified original package is available on Kiki's Google Drive for this game. Uncheck "
                L"\"Use Kiki's Google Drive\" to download from the original publisher.";
        }
        return transfer;
    }
    // Reject stale selections even if called directly, with a valid
    // mirror ID, or with a grant from a previous account.
    if (!stern::supportsSdImage(image.platform, image.secure)) {
        transfer.unavailableReason = L"This card format is unavailable in this build.";
        return transfer;
    }
    if (usesRomSet(image)) {
        if (preferKikiDrive) {
            transfer.fromKikiDrive = true;
            transfer.host = std::wstring(download_source::kDriveHost);
            transfer.sourceName = L"ROM sets";
            if (romSetAvailable(image)) {
                transfer.url = google_drive::romSetDownloadUrl(image.packageDriveFileId);
            } else {
                transfer.unavailableReason =
                    L"No verified ROM set is available for this release. Choose another release, or uncheck "
                    L"\"Use Kiki's Google Drive\" for Stern's image.";
            }
            return transfer;
        }
    }
    if (preferKikiDrive && !image.driveFileId.empty()) {
        transfer.url = drive::downloadUrl(image.driveFileId);
        transfer.host = std::wstring(download_source::kDriveHost);
        transfer.sourceName = L"Kiki's Google Drive";
        transfer.fromKikiDrive = true;
        return transfer;
    }
    transfer.url = image.url;
    transfer.host = std::wstring(kDownloadHost);
    transfer.sourceName = L"Stern";
    transfer.mirrorMissing = preferKikiDrive;
    return transfer;
}

RowText rowText(const GameDownloadChoice &choice, bool preferKikiDrive) {
    RowText text;
    text.title = choice.displayName;
    if (usesIndependentPackage(*choice.image) && choice.image->packageFileName.size() >= 9 &&
        choice.image->packageFileName.compare(choice.image->packageFileName.size() - 9, 9, L".kiki-rom") ==
            0) {
        text.detail = L"v" + choice.image->version + L" Ã‚Â· Prepared Windows game Ã‚Â· " +
                      gigabytes(choice.image->packageBytes) + L" Ã‚Â· Kiki's Drive";
        return text;
    }
    if (usesIndependentPackage(*choice.image)) {
        std::wstring sourceLabel;
        if ((preferKikiDrive || usesDriveOnlyPackage(*choice.image))) {
            sourceLabel = L" Ã‚Â· Kiki's Drive";
        } else {
            sourceLabel = L" Ã‚Â· Original publisher";
        }
        text.detail = L"v" + choice.image->version + L" Ã‚Â· Original game package Ã‚Â· " +
                      gigabytes(choice.image->bytes) + (sourceLabel);
        return text;
    }
    if (usesRomSet(*choice.image)) {
        const bool package = preferKikiDrive && romSetAvailable(*choice.image);
        std::wstring sourceLabel;
        if (preferKikiDrive) {
            std::wstring message;
            if (package) {
                message = L"ROM set";
            } else {
                message = L"ROM set unavailable";
            }
            sourceLabel = (message);
        } else {
            const wchar_t *systemLabel;
            if (choice.image->secure) {
                systemLabel = L"Encrypted Stern SD-card image";
            } else {
                systemLabel = L"Stern SD-card image";
            }
            sourceLabel = (systemLabel);
        }
        text.detail = L"v" + choice.image->version + L" Ã‚Â· " + (sourceLabel);
        const auto bytes = downloadBytesForTransfer(*choice.image, preferKikiDrive);
        if (bytes) {
            text.detail += kSeparator + gigabytes(bytes);
        }
        return text;
    }
    // Spike 1 downloads are plain .iso images without a card size.
    std::wstring cardLabel;
    if (choice.image->sizeLabel.empty()) {
        cardLabel = std::wstring();
    } else {
        cardLabel = kSeparator + choice.image->sizeLabel + L" card";
    }
    std::wstring sizeLabel;
    if (choice.image->bytes) {
        sizeLabel = gigabytes(choice.image->bytes);
    } else {
        sizeLabel = L"size not recorded";
    }
    text.detail = L"v" + choice.image->version + (cardLabel) + kSeparator + (sizeLabel);
    return text;
}

std::vector<RowBadge> rowBadges(const GameDownloadChoice &choice, const LocalCopy &copy,
                                bool preferKikiDrive) {
    std::vector<RowBadge> badges;
    if (copy.installed) {
        badges.push_back({L"Installed", BadgeTone::Accent});
    }
    switch (choice.support) {
        case Support::InstallableSystem:
            badges.push_back({L"System package", BadgeTone::Neutral});
            break;
        case Support::Supported:
            badges.push_back({L"Supported", BadgeTone::Accent});
            break;
        case Support::Unknown:
            badges.push_back({L"Profile unknown", BadgeTone::Neutral});
            break;
        case Support::NoProfile:
            badges.push_back({L"No exact profile", BadgeTone::Neutral});
            break;
    }
    const bool package = preferKikiDrive && romSetAvailable(*choice.image);
    if (package) {
        badges.push_back({L"ROM set", BadgeTone::Accent});
    } else if (preferKikiDrive && usesRomSet(*choice.image)) {
        badges.push_back({L"ROM set unavailable", BadgeTone::Warning});
    } else if (choice.image->secure) {
        badges.push_back({L"Encrypted", BadgeTone::Warning});
    }
    if (preferKikiDrive &&
        ((usesIndependentPackage(*choice.image) && !choice.image->packageDriveFileId.empty()) ||
         (!usesRomSet(*choice.image) && !choice.image->driveFileId.empty()))) {
        badges.push_back({L"On Kiki's Drive", BadgeTone::Neutral});
    }
    if (copy.downloaded) {
        badges.push_back({L"Downloaded", BadgeTone::Accent});
    } else if (copy.partialBytes) {
        badges.push_back({L"Partial " + gigabytes(copy.partialBytes), BadgeTone::Neutral});
    }
    return badges;
}

BadgeTone rowTone(const GameDownloadChoice &choice, bool preferKikiDrive) {
    if (!choice.image || !choice.supported()) {
        return BadgeTone::Neutral;
    }
    if (usesRomSet(*choice.image) && preferKikiDrive) {
        if (romSetAvailable(*choice.image)) {
            return BadgeTone::Accent;
        }
        return BadgeTone::Warning;
    }
    if (choice.image->secure) {
        return BadgeTone::Warning;
    }
    return BadgeTone::Accent;
}

std::uint64_t requiredFreeBytes(std::uint64_t archiveBytes) {
    return archiveBytes * kFreeSpaceMultiplier;
}

bool enoughFreeSpace(std::uint64_t archiveBytes, const FreeSpace &free) {
    // An unknown size or an unmeasurable volume lets the download try; the
    // extractor re-checks space with real numbers later.
    return !archiveBytes || !free.known || free.bytes >= requiredFreeBytes(archiveBytes);
}

std::wstring destinationLine(const std::wstring &libraryRoot, const FreeSpace &free) {
    std::wstring line = L"Saves to " + downloadsFolder(libraryRoot);
    if (free.known) {
        line += kSeparator + gigabytes(free.bytes) + L" free";
    }
    return line;
}

std::wstring catalogLine(std::wstring_view capturedUtc, std::size_t downloads,
                         std::wstring_view sourceTitle) {
    std::wstring downloadLabel;
    if (downloads == 1) {
        downloadLabel = L" download";
    } else {
        downloadLabel = L" downloads";
    }
    return L"Catalog captured " + std::wstring(capturedUtc) + kSeparator + std::to_wstring(downloads) +
           (downloadLabel) + kSeparator + L"from " + std::wstring(sourceTitle);
}

RowNotice sternImageWarning(const GameDownloadOffer &image, const TransferPlan &transfer) {
    (void)image;
    (void)transfer;
    return {};
}

RowNotice rowNotice(const GameDownloadChoice &choice, const TransferPlan &transfer, const LocalCopy &copy,
                    const FreeSpace &free) {
    RowNotice notice;
    const auto add = [&notice](const std::wstring &sentence) {
        if (!notice.text.empty()) {
            notice.text += L"  ";
        }
        notice.text += sentence;
    };
    if (copy.downloaded) {
        add(L"A local copy is available. Kiki will verify it before installation.");
    } else if (!enoughFreeSpace(downloadBytesForTransfer(*choice.image, transfer.fromKikiDrive), free)) {
        const std::uint64_t bytes = downloadBytesForTransfer(*choice.image, transfer.fromKikiDrive);
        add(L"Not enough free space: " + gigabytes(free.bytes) + L" free, about " +
            gigabytes(requiredFreeBytes(bytes)) +
            L" needed for the download, temporary files and installation.");
        notice.warning = true;
    }
    if (!transfer.unavailableReason.empty()) {
        add(transfer.unavailableReason);
        notice.warning = true;
    } else if (const auto *offer = systemOffer(*choice.image)) {
        add(offer->notice);
    } else if (usesRomSet(*choice.image) && transfer.fromKikiDrive) {
        add(L"This ROM set includes an encrypted download receipt linked to your Google account.");
    } else if (const auto warning = sternImageWarning(*choice.image, transfer); !warning.text.empty()) {
        add(warning.text);
        notice.warning = true;
    }
    if (transfer.mirrorMissing && !copy.downloaded) {
        add(L"Kiki's Google Drive has no copy of this image yet, so it comes "
            L"from Stern this time.");
    }
    return notice;
}

PrimaryButton primaryButtonFor(const PrimaryInputs &inputs) {
    PrimaryButton button;
    if (!inputs.downloading && inputs.choicesReady && inputs.rowSelected && inputs.installedGame) {
        return {PrimaryAction::UseInstalledGame, L"Finish table setup", true};
    }
    if (inputs.downloading) {
        button.action = PrimaryAction::CancelDownload;
        button.label = L"Cancel download";
        button.enabled = true;
        return button;
    }
    if (!inputs.choicesReady || !inputs.rowSelected) {
        button.action = PrimaryAction::None;
        button.label = L"Download";
        button.enabled = false;
        return button;
    }
    if (inputs.copy.downloaded) {
        button.action = PrimaryAction::InstallDownloadedCopy;
        button.label = L"Install downloaded copy";
        button.enabled = true;
        return button;
    }
    button.enabled = enoughFreeSpace(inputs.archiveBytes, inputs.free);
    if (inputs.copy.partialBytes) {
        button.action = PrimaryAction::ResumeDownload;
        std::wstring totalLabel;
        if (inputs.archiveBytes) {
            totalLabel = L" of " + gigabytes(inputs.archiveBytes) + L")";
        } else {
            totalLabel = L" GB so far)";
        }
        button.label = L"Resume download (" + gigabytesText(inputs.copy.partialBytes) + (totalLabel);
        return button;
    }
    button.action = PrimaryAction::Download;
    button.label = L"Download";
    return button;
}

std::wstring progressText(const std::wstring &fileName, std::uint64_t done, std::uint64_t total,
                          double bytesPerSecond) {
    std::wstring totalLabel;
    if (total) {
        totalLabel = L" of " + gigabytes(total);
    } else {
        totalLabel = L" GB";
    }
    std::wstring text = L"Downloading " + fileName + L": " + gigabytesText(done) + (totalLabel);
    if (bytesPerSecond > 0) {
        text += L" (" + megabytesPerSecondText(bytesPerSecond) + L" MB/s)";
    }
    return text;
}

bool ProgressThrottle::shouldPost(std::uint64_t done, std::uint64_t total, std::uint64_t nowMs) {
    const bool lastByte = total && done >= total;
    if (posted && !lastByte && nowMs - lastPostMs < kIntervalMs) {
        return false;
    }
    posted = true;
    lastPostMs = nowMs;
    return true;
}

void TransferRate::sample(std::uint64_t bytes, std::uint64_t nowMs) {
    samples_.push_back({bytes, nowMs});
    while (samples_.size() > 1 && nowMs - samples_.front().ms > kWindowMs) {
        samples_.pop_front();
    }
}

void TransferRate::reset() {
    samples_.clear();
}

double TransferRate::bytesPerSecond() const {
    if (samples_.size() < 2) {
        return 0.0;
    }
    const Sample &first = samples_.front();
    const Sample &last = samples_.back();
    if (last.ms <= first.ms || last.bytes < first.bytes) {
        return 0.0;
    }
    return static_cast<double>(last.bytes - first.bytes) * 1000.0 / static_cast<double>(last.ms - first.ms);
}

} // namespace kiki::native::game_download
