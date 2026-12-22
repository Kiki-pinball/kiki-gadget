#include "SternDownloadPlan.h"
#include "../archive/rom_set/RomSet.h"
#include "../../download_accounts/GoogleDriveAccount.h"

#include "../download_source/DownloadSource.h"
#include "../../updates/download/DriveUrls.h"
#include "../../game_library/GameNames.h"

#include <algorithm>
#include <cwctype>
#include <map>

namespace kiki::native::stern_download {

bool matchesRequestedRelease(const stern::SdImage &image,
                             std::wstring_view gameDirectory,
                             std::wstring_view version) {
    if (gameDirectory.empty() && version.empty()) return true;
    return !gameDirectory.empty() && !version.empty() && image.platform == L"spike2" &&
        imageGameDirectory(image) == gameDirectory && image.version == version;
}

namespace {

constexpr wchar_t kSeparator[] = L" · ";

constexpr wchar_t kUnsupportedNewer[] =
    L"newer than any Kiki profile. It will not run until a matching profile is available";
constexpr wchar_t kUnsupportedMissing[] =
    L"missing a Kiki profile for this edition. It will not run until one is available";

std::wstring folded(std::wstring_view value) {
    std::wstring result;
    result.reserve(value.size());
    for (wchar_t character : value) {
        character = static_cast<wchar_t>(std::towlower(character));
        if (character == L'é') character = L'e';
        result.push_back(character);
    }
    return result;
}

std::wstring uppercase(std::wstring_view value) {
    std::wstring result(value);
    for (wchar_t &character : result)
        character = static_cast<wchar_t>(std::towupper(character));
    return result;
}

std::wstring_view gamePart(std::wstring_view profileId) {
    return profileId.substr(0, profileId.find(L'/'));
}

std::wstring_view versionPart(std::wstring_view profileId) {
    const std::size_t slash = profileId.find(L'/');
    return slash == std::wstring_view::npos ? std::wstring_view()
                                            : profileId.substr(slash + 1);
}

// The catalog spells editions as Stern's site does; the app's display
// convention (SternReleasePresentation) writes Premium out in full.
std::wstring editionLabel(std::wstring_view edition) {
    if (edition == L"Pre") return L"Premium";
    return std::wstring(edition);
}

int editionRank(std::wstring_view edition) {
    if (edition == L"Pro") return 0;
    if (edition == L"Pre") return 1;
    if (edition == L"LE") return 2;
    // The Beatles' trim ladder, lowest to highest.
    if (edition == L"Gold") return 0;
    if (edition == L"Platinum") return 1;
    if (edition == L"Diamond") return 2;
    return 3;
}

// Profile ids this image would run under: the id the catalog recorded and
// the GAME/VERSION shape derived from its game id, which also recognizes a
// profile added to the runtime after the catalog was captured.
std::vector<std::wstring> candidateProfileIds(const stern::SdImage &image) {
    std::vector<std::wstring> ids;
    if (!image.profileId.empty()) ids.push_back(image.profileId);
    const std::wstring derived = uppercase(image.gameId) + L"/" + image.version;
    if (std::find(ids.begin(), ids.end(), derived) == ids.end())
        ids.push_back(derived);
    return ids;
}

bool contains(const std::vector<std::wstring> &values,
              const std::wstring &value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}

std::wstring gigabytes(std::uint64_t bytes) {
    return gigabytesText(bytes) + L" GB";
}

// One decimal place, "12.3", in integer arithmetic for the same reason as
// gigabytesText: no locale-dependent separators.
std::wstring megabytesPerSecondText(double bytesPerSecond) {
    const auto tenths = static_cast<std::uint64_t>(
        bytesPerSecond < 0 ? 0 : bytesPerSecond / 100'000.0 + 0.5);
    return std::to_wstring(tenths / 10) + L"." + std::to_wstring(tenths % 10);
}

}  // namespace

int compareVersions(std::wstring_view left, std::wstring_view right) {
    std::size_t leftAt = 0;
    std::size_t rightAt = 0;
    while (leftAt < left.size() || rightAt < right.size()) {
        unsigned long long leftValue = 0;
        unsigned long long rightValue = 0;
        while (leftAt < left.size() && std::iswdigit(left[leftAt]))
            leftValue = leftValue * 10 + (left[leftAt++] - L'0');
        while (rightAt < right.size() && std::iswdigit(right[rightAt]))
            rightValue = rightValue * 10 + (right[rightAt++] - L'0');
        if (leftValue != rightValue) return leftValue < rightValue ? -1 : 1;
        if (leftAt < left.size()) ++leftAt;
        if (rightAt < right.size()) ++rightAt;
    }
    return 0;
}

bool SternDownloadChoice::coversEdition(std::wstring_view edition) const {
    return std::find(editions.begin(), editions.end(), edition) != editions.end();
}

const std::vector<SystemOffer> &systemOffers() {
    static const auto catalog = [] {
        std::vector<SystemOffer> offers;
        std::sort(offers.begin(), offers.end(), [](const auto &a, const auto &b) { return a.order < b.order; });
        return offers;
    }();
    return catalog;
}

const SystemOffer *systemOffer(const stern::SdImage &image) {
    for (const auto &entry : systemOffers())
        if (entry.image.platform == image.platform && entry.image.gameId == image.gameId &&
            entry.image.version == image.version) return &entry;
    return nullptr;
}

PlatformFilter platformFor(std::wstring_view platform) {
    if (platform == L"spike2") return PlatformFilter::Spike2;
    if (stern::supportsSdImage(platform, true)) return PlatformFilter::AdditionalCard;
    int index = static_cast<int>(PlatformFilter::FirstSystem);
    for (const auto &offer : systemOffers()) {
        if (offer.image.platform == platform) return static_cast<PlatformFilter>(index);
        ++index;
    }
    return PlatformFilter::All;
}

bool systemFilter(PlatformFilter filter) { return filter >= PlatformFilter::FirstSystem; }

bool driveOnlyFilter(PlatformFilter filter) {
    if (!systemFilter(filter)) return false;
    for (const auto &entry : systemOffers())
        if (platformFor(entry.image.platform) == filter && !entry.image.url.empty()) return false;
    return true;
}

bool usesDriveOnlyPackage(const stern::SdImage &image) {
    const auto *entry = systemOffer(image);
    return entry && entry->image.url.empty();
}

bool usesIndependentPackage(const stern::SdImage &image) { return systemOffer(image) != nullptr; }

std::vector<SternDownloadChoice> independentChoices() {
    std::vector<SternDownloadChoice> choices;
    for (const auto &entry : systemOffers()) {
        std::vector<std::wstring> editions;
        if (!entry.image.edition.empty()) editions.push_back(entry.image.edition);
        choices.push_back({&entry.image, editions, folderDisplayName(entry.image), Support::InstallableSystem});
    }
    return choices;
}

std::vector<SternDownloadChoice> planDownloadChoices(
    const std::vector<stern::SdImage> &catalog,
    const std::vector<std::wstring> &supportedProfileIds) {
    // Group by download URL in first-seen order: Premium and LE (and the
    // Beatles trims) list one shared file.
    std::vector<std::wstring> urls;
    std::map<std::wstring, std::vector<const stern::SdImage *>> groups;
    for (const stern::SdImage &image : catalog) {
        if (image.url.empty() || !stern::supportsSdImage(image.platform, image.secure)) continue;
        auto [group, inserted] = groups.try_emplace(image.url);
        if (inserted) urls.push_back(image.url);
        group->second.push_back(&image);
    }

    std::vector<SternDownloadChoice> choices;
    choices.reserve(urls.size());
    for (const std::wstring &url : urls) {
        const std::vector<const stern::SdImage *> &rows = groups[url];
        SternDownloadChoice choice;
        // The row with a profile id speaks for the group, and when Premium
        // and LE share one file the LE row does: the file is the LE image
        // and the table folder is named after it.
        choice.image = rows.front();
        for (const stern::SdImage *row : rows) {
            if (row->profileId.empty()) continue;
            if (choice.image->profileId.empty() || row->edition == L"LE")
                choice.image = row;
            if (row->edition == L"LE") break;
        }
        bool supported = false;
        bool newerThanProfile = false;
        for (const stern::SdImage *row : rows) {
            if (!row->edition.empty() && !contains(choice.editions, row->edition))
                choice.editions.push_back(row->edition);
            for (const std::wstring &candidate : candidateProfileIds(*row)) {
                if (contains(supportedProfileIds, candidate)) supported = true;
                for (const std::wstring &known : supportedProfileIds) {
                    if (gamePart(known) == gamePart(candidate) &&
                        compareVersions(versionPart(known), versionPart(candidate)) < 0)
                        newerThanProfile = true;
                }
            }
        }
        std::stable_sort(choice.editions.begin(), choice.editions.end(),
                         [](const std::wstring &left, const std::wstring &right) {
                             return editionRank(left) < editionRank(right);
                         });
        choice.support = supported          ? Support::Supported
                         : newerThanProfile ? Support::NewerThanProfile
                                            : Support::NoProfile;

        const bool lePremium = choice.editions.size() == 2 &&
            contains(choice.editions, L"Pre") && contains(choice.editions, L"LE");
        choice.displayName = choice.image->title;
        if (lePremium) {
            choice.displayName += L" LE/Premium";
        } else {
            for (std::size_t index = 0; index < choice.editions.size(); ++index)
                choice.displayName += (index == 0 ? L" " : L"/") +
                                      editionLabel(choice.editions[index]);
        }
        choices.push_back(std::move(choice));
    }

    const auto leadingRank = [](const SternDownloadChoice &choice) {
        return choice.editions.empty() ? editionRank(L"")
                                       : editionRank(choice.editions.front());
    };
    std::stable_sort(choices.begin(), choices.end(),
                     [&](const SternDownloadChoice &left,
                         const SternDownloadChoice &right) {
                         const std::wstring leftTitle =
                             folded(left.image->title);
                         const std::wstring rightTitle =
                             folded(right.image->title);
                         if (leftTitle != rightTitle)
                             return leftTitle < rightTitle;
                         const int byVersion = compareVersions(
                             left.image->version, right.image->version);
                         if (byVersion != 0) return byVersion > 0;
                         return leadingRank(left) < leadingRank(right);
                     });
    return choices;
}

std::vector<SternDownloadChoice> latestDownloadChoices(
    const std::vector<SternDownloadChoice> &choices) {
    std::vector<SternDownloadChoice> latest;
    for (const auto &choice : choices) {
        if (!choice.image) continue;
        auto existing = std::find_if(latest.begin(), latest.end(), [&](const auto &candidate) {
            return candidate.image->gameId == choice.image->gameId &&
                   candidate.image->platform == choice.image->platform;
        });
        if (existing == latest.end()) {
            latest.push_back(choice);
            continue;
        }
        const int comparison = compareVersions(existing->image->version, choice.image->version);
        if (comparison < 0) {
            *existing = choice;
        } else if (comparison == 0) {
            /* Distinct current files for one game/version remain visible. */
            latest.push_back(choice);
        }
    }
    return latest;
}

std::vector<SternDownloadChoice> matchingChoices(
    const std::vector<SternDownloadChoice> &choices,
    std::wstring_view titleQuery) {
    std::wstring query = folded(titleQuery);
    const auto notSpace = [](wchar_t character) {
        return !std::iswspace(character);
    };
    query.erase(query.begin(),
                std::find_if(query.begin(), query.end(), notSpace));
    query.erase(std::find_if(query.rbegin(), query.rend(), notSpace).base(),
                query.end());
    std::vector<SternDownloadChoice> matches;
    for (const SternDownloadChoice &choice : choices) {
        if (query.empty() ||
            folded(choice.image->title).find(query) != std::wstring::npos)
            matches.push_back(choice);
    }
    return matches;
}

std::vector<SternDownloadChoice> filterChoices(
    const std::vector<SternDownloadChoice> &choices,
    const ChoiceFilter &filter) {
    std::vector<SternDownloadChoice> result =
        matchingChoices(choices, filter.titleQuery);
    if (filter.platform != PlatformFilter::All) {
        result.erase(std::remove_if(result.begin(), result.end(),
            [&](const SternDownloadChoice &choice) {
                return !choice.image || platformFor(choice.image->platform) != filter.platform;
            }), result.end());
    }
    if (filter.support == SupportFilter::Supported)
        result.erase(std::remove_if(result.begin(), result.end(),
                                    [](const SternDownloadChoice &choice) {
                                        return !choice.supported();
                                    }),
                     result.end());
    else if (filter.support == SupportFilter::Unsupported)
        result.erase(std::remove_if(result.begin(), result.end(),
                                    [](const SternDownloadChoice &choice) {
                                        return choice.supported();
                                    }),
                     result.end());
    if (filter.edition != EditionFilter::All) {
        const bool pro = filter.edition == EditionFilter::Pro;
        result.erase(std::remove_if(result.begin(), result.end(),
                                    [pro](const SternDownloadChoice &choice) {
                                        return pro ? !choice.coversEdition(L"Pro")
                                                   : !choice.coversEdition(L"Pre") &&
                                                         !choice.coversEdition(L"LE");
                                    }),
                     result.end());
    }
    return result;
}

bool usesRomSet(const stern::SdImage &image) {
    return image.secure && stern::supportsSdImage(image.platform, true);
}

bool romSetAvailable(const stern::SdImage &image) {
    return usesRomSet(image) && !image.packageFileName.empty() &&
        image.packageFileName == downloadFileName(image) &&
        !image.packageDriveFileId.empty() && image.packageBytes &&
        image.packageSha256.size() == 64 &&
        std::all_of(image.packageSha256.begin(), image.packageSha256.end(),
            [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

std::wstring downloadFileName(const stern::SdImage &image) {
    if (usesIndependentPackage(image)) return image.packageFileName;
    if (usesRomSet(image)) {
        const auto game = imageGameDirectory(image);
        std::string set;
        if (!rom_set::setNameForGame(std::string(game.begin(), game.end()),
                std::string(image.version.begin(), image.version.end()), &set)) return {};
        return std::wstring(set.begin(), set.end()) + L".zip";
    }
    const std::size_t slash = image.url.find_last_of(L'/');
    return slash == std::wstring::npos ? image.url : image.url.substr(slash + 1);
}

std::wstring downloadFileNameForTransfer(const stern::SdImage &image,
                                         bool preferKikiDrive) {
    if (usesIndependentPackage(image)) return image.packageFileName;
    if (usesRomSet(image) && preferKikiDrive)
        return downloadFileName(image);
    const std::size_t slash = image.url.find_last_of(L'/');
    return slash == std::wstring::npos ? image.url : image.url.substr(slash + 1);
}

std::uint64_t downloadBytesForTransfer(const stern::SdImage &image,
                                       bool preferKikiDrive) {
    if (usesRomSet(image) && preferKikiDrive)
        return romSetAvailable(image) ? image.packageBytes + rom_set::kMemberOverhead : 0;
    return image.bytes;
}

std::wstring downloadsFolder(const std::wstring &libraryRoot) {
    std::wstring result = libraryRoot;
    if (!result.empty() && result.back() != L'\\' && result.back() != L'/')
        result += L'\\';
    return result + L"downloads";
}

std::wstring downloadDestination(const std::wstring &libraryRoot,
                                 const stern::SdImage &image) {
    return downloadsFolder(libraryRoot) + L"\\" + downloadFileName(image);
}

std::wstring downloadDestinationForTransfer(const std::wstring &libraryRoot,
                                             const stern::SdImage &image,
                                             bool preferKikiDrive) {
    return downloadsFolder(libraryRoot) + L"\\" +
        downloadFileNameForTransfer(image, preferKikiDrive);
}

std::wstring landingLeaf(const stern::SdImage &image) {
    std::wstring gameId = image.gameId;
    for (wchar_t &character : gameId)
        character = static_cast<wchar_t>(std::towlower(character));
    return gameId + L"-" + image.version;
}

std::wstring folderDisplayName(const stern::SdImage &image) {
    const auto canonical = game_names::canonical(image.gameId, image.title, image.edition);
    if (!canonical.empty()) return canonical;
    const std::wstring edition = editionLabel(image.edition);
    return edition.empty() ? image.title : image.title + L" " + edition;
}

std::wstring gigabytesText(std::uint64_t bytes) {
    // Round to tenths in integer arithmetic; formatting doubles would drag
    // locale-dependent decimal separators into a machine-facing string.
    const std::uint64_t tenths = (bytes + 50'000'000ULL) / 100'000'000ULL;
    return std::to_wstring(tenths / 10) + L"." + std::to_wstring(tenths % 10);
}

TransferMethod transferMethod(const stern::SdImage &image,
                              bool fromKikiDrive) {
    if (usesDriveOnlyPackage(image)) return TransferMethod::DriveGatewayPackage;
    if (usesIndependentPackage(image))
        return fromKikiDrive ? TransferMethod::DriveGatewayPackage : TransferMethod::PublisherPackage;
    if (!fromKikiDrive) return TransferMethod::SternDirect;
    return usesRomSet(image) ? TransferMethod::DriveGatewayPackage
                                 : TransferMethod::DriveGatewayImage;
}

TransferPlan planTransfer(const stern::SdImage &image, bool preferKikiDrive) {
    TransferPlan transfer;
    if (usesDriveOnlyPackage(image)) {
        transfer.fromKikiDrive = true;
        transfer.host = std::wstring(download_source::kDriveHost);
        transfer.sourceName = L"Kiki's Google Drive";
        if (!image.packageDriveFileId.empty() && image.packageBytes && image.packageSha256.size() == 64)
            transfer.url = drive::downloadUrl(image.packageDriveFileId);
        else transfer.unavailableReason = L"The game package is not available on Kiki's Drive yet.";
        return transfer;
    }
    if (usesIndependentPackage(image)) {
        transfer.fromKikiDrive = preferKikiDrive;
        transfer.host = preferKikiDrive ? std::wstring(download_source::kDriveHost) :
            image.url.rfind(L"https://",0)==0 ? image.url.substr(8,image.url.find(L'/',8)-8) : L"";
        transfer.sourceName = preferKikiDrive ? L"Kiki's Google Drive" : systemOffer(image)->publisher;
        if (!preferKikiDrive) transfer.url = image.url;
        else if (!image.packageDriveFileId.empty()) transfer.url = drive::downloadUrl(image.packageDriveFileId);
        else transfer.unavailableReason = L"No verified original package is available on Kiki's Google Drive for this game. Uncheck \"Use Kiki's Google Drive\" to download from the original publisher.";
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
            if (romSetAvailable(image))
                transfer.url = google_drive::romSetDownloadUrl(image.packageDriveFileId);
            else transfer.unavailableReason =
                L"No verified ROM set is available for this release. Choose another release, or uncheck \"Use Kiki's Google Drive\" for Stern's image.";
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

RowText rowText(const SternDownloadChoice &choice, bool preferKikiDrive) {
    RowText text;
    text.title = choice.displayName;
    if (usesIndependentPackage(*choice.image) && choice.image->packageFileName.size() >= 9 && choice.image->packageFileName.compare(choice.image->packageFileName.size() - 9, 9, L".kiki-rom") == 0) {
        text.detail = L"v" + choice.image->version + L" · Prepared Windows game · " +
            gigabytes(choice.image->packageBytes) + L" · Kiki's Drive";
        return text;
    }
    if (usesIndependentPackage(*choice.image)) {
        text.detail = L"v" + choice.image->version + L" · Original game package · " +
            gigabytes(choice.image->bytes) + ((preferKikiDrive || usesDriveOnlyPackage(*choice.image)) ? L" · Kiki's Drive" : L" · Original publisher");
        return text;
    }
    if (usesRomSet(*choice.image)) {
        const bool package = preferKikiDrive && romSetAvailable(*choice.image);
        text.detail = L"v" + choice.image->version + L" · " +
            (preferKikiDrive ? (package ? L"ROM set" : L"ROM set unavailable")
                            : (choice.image->secure ? L"Encrypted Stern SD-card image" : L"Stern SD-card image"));
        const auto bytes = downloadBytesForTransfer(*choice.image, preferKikiDrive);
        if (bytes) text.detail += kSeparator + gigabytes(bytes);
        return text;
    }
    // Spike 1 downloads are plain .iso images without a card size.
    text.detail = L"v" + choice.image->version +
                  (choice.image->sizeLabel.empty()
                       ? std::wstring()
                       : kSeparator + choice.image->sizeLabel + L" card") +
                  kSeparator +
                  (choice.image->bytes ? gigabytes(choice.image->bytes)
                                       : L"size not recorded");
    return text;
}

std::vector<RowBadge> rowBadges(const SternDownloadChoice &choice,
                                const LocalCopy &copy, bool preferKikiDrive) {
    std::vector<RowBadge> badges;
    if (copy.installed) badges.push_back({L"Installed", BadgeTone::Accent});
    switch (choice.support) {
        case Support::InstallableSystem:
            badges.push_back({L"System package", BadgeTone::Neutral});
            break;
        case Support::Supported:
            badges.push_back({L"Supported", BadgeTone::Accent});
            break;
        case Support::NewerThanProfile:
            badges.push_back({L"Newer than any profile", BadgeTone::Warning});
            break;
        case Support::NoProfile:
            badges.push_back({L"No profile yet", BadgeTone::Warning});
            break;
    }
    const bool package = preferKikiDrive && romSetAvailable(*choice.image);
    if (package)
        badges.push_back({L"ROM set", BadgeTone::Accent});
    else if (preferKikiDrive && usesRomSet(*choice.image))
        badges.push_back({L"ROM set unavailable", BadgeTone::Warning});
    else if (choice.image->secure)
        badges.push_back({L"Encrypted", BadgeTone::Warning});
    if (preferKikiDrive && ((usesIndependentPackage(*choice.image) && !choice.image->packageDriveFileId.empty()) ||
        (!usesRomSet(*choice.image) && !choice.image->driveFileId.empty())))
        badges.push_back({L"On Kiki's Drive", BadgeTone::Neutral});
    if (copy.downloaded)
        badges.push_back({L"Downloaded", BadgeTone::Accent});
    else if (copy.partialBytes)
        badges.push_back({L"Partial " + gigabytes(copy.partialBytes),
                          BadgeTone::Neutral});
    return badges;
}

BadgeTone rowTone(const SternDownloadChoice &choice, bool preferKikiDrive) {
    if (!choice.image || !choice.supported()) return BadgeTone::Warning;
    if (usesRomSet(*choice.image) && preferKikiDrive)
        return romSetAvailable(*choice.image) ? BadgeTone::Accent : BadgeTone::Warning;
    return choice.image->secure ? BadgeTone::Warning : BadgeTone::Accent;
}

std::uint64_t requiredFreeBytes(std::uint64_t archiveBytes) {
    return archiveBytes * kFreeSpaceMultiplier;
}

bool enoughFreeSpace(std::uint64_t archiveBytes, const FreeSpace &free) {
    // An unknown size or an unmeasurable volume lets the download try; the
    // extractor re-checks space with real numbers later.
    return !archiveBytes || !free.known ||
           free.bytes >= requiredFreeBytes(archiveBytes);
}

std::wstring destinationLine(const std::wstring &libraryRoot,
                             const FreeSpace &free) {
    std::wstring line = L"Saves to " + downloadsFolder(libraryRoot);
    if (free.known) line += kSeparator + gigabytes(free.bytes) + L" free";
    return line;
}

std::wstring catalogLine(std::wstring_view capturedUtc, std::size_t downloads,
                         std::wstring_view sourceTitle) {
    return L"Catalog captured " + std::wstring(capturedUtc) + kSeparator +
           std::to_wstring(downloads) +
           (downloads == 1 ? L" download" : L" downloads") + kSeparator +
           L"from " + std::wstring(sourceTitle);
}

RowNotice sternImageWarning(const stern::SdImage &image, const TransferPlan &transfer) {
    (void)image;
    (void)transfer;
    return {};
}

RowNotice rowNotice(const SternDownloadChoice &choice,
                    const TransferPlan &transfer, const LocalCopy &copy,
                    const FreeSpace &free) {
    RowNotice notice;
    const auto add = [&notice](const std::wstring &sentence) {
        if (!notice.text.empty()) notice.text += L"  ";
        notice.text += sentence;
    };
    if (!choice.supported()) {
        add(choice.displayName + L" v" + choice.image->version + L" is " +
            (choice.support == Support::NewerThanProfile ? kUnsupportedNewer
                                                         : kUnsupportedMissing) +
            L".");
        notice.warning = true;
    }
    if (copy.downloaded) {
        add(L"A local copy is available. Kiki will verify it before installation.");
    } else if (!enoughFreeSpace(
                   downloadBytesForTransfer(*choice.image, transfer.fromKikiDrive), free)) {
        const std::uint64_t bytes = downloadBytesForTransfer(
            *choice.image, transfer.fromKikiDrive);
        add(L"Not enough free space: " + gigabytes(free.bytes) +
            L" free, about " + gigabytes(requiredFreeBytes(bytes)) +
            L" needed for the download, temporary files and installation.");
        notice.warning = true;
    }
    if (!transfer.unavailableReason.empty()) {
        add(transfer.unavailableReason);
        notice.warning = true;
    } else if (const auto *offer = systemOffer(*choice.image))
        add(offer->notice);
    else if (usesRomSet(*choice.image) && transfer.fromKikiDrive)
        add(L"This ROM set includes an encrypted download receipt linked to your Google account.");
    else if (const auto warning = sternImageWarning(*choice.image, transfer);
             !warning.text.empty()) {
        add(warning.text);
        notice.warning = true;
    }
    if (transfer.mirrorMissing && !copy.downloaded)
        add(L"Kiki's Google Drive has no copy of this image yet, so it comes "
            L"from Stern this time.");
    return notice;
}

PrimaryButton primaryButtonFor(const PrimaryInputs &inputs) {
    PrimaryButton button;
    if (!inputs.downloading && inputs.choicesReady && inputs.rowSelected && inputs.installedGame)
        return {PrimaryAction::UseInstalledGame, L"Finish table setup", true};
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
        button.label = L"Resume download (" + gigabytesText(inputs.copy.partialBytes) +
                       (inputs.archiveBytes
                            ? L" of " + gigabytes(inputs.archiveBytes) + L")"
                            : L" GB so far)");
        return button;
    }
    button.action = PrimaryAction::Download;
    button.label = L"Download";
    return button;
}

std::wstring progressText(const std::wstring &fileName, std::uint64_t done,
                          std::uint64_t total, double bytesPerSecond) {
    std::wstring text = L"Downloading " + fileName + L": " + gigabytesText(done) +
                        (total ? L" of " + gigabytes(total) : L" GB");
    if (bytesPerSecond > 0)
        text += L" (" + megabytesPerSecondText(bytesPerSecond) + L" MB/s)";
    return text;
}

bool ProgressThrottle::shouldPost(std::uint64_t done, std::uint64_t total,
                                  std::uint64_t nowMs) {
    const bool lastByte = total && done >= total;
    if (posted && !lastByte && nowMs - lastPostMs < kIntervalMs) return false;
    posted = true;
    lastPostMs = nowMs;
    return true;
}

void TransferRate::sample(std::uint64_t bytes, std::uint64_t nowMs) {
    samples_.push_back({bytes, nowMs});
    while (samples_.size() > 1 && nowMs - samples_.front().ms > kWindowMs)
        samples_.pop_front();
}

void TransferRate::reset() { samples_.clear(); }

double TransferRate::bytesPerSecond() const {
    if (samples_.size() < 2) return 0.0;
    const Sample &first = samples_.front();
    const Sample &last = samples_.back();
    if (last.ms <= first.ms || last.bytes < first.bytes) return 0.0;
    return static_cast<double>(last.bytes - first.bytes) * 1000.0 /
           static_cast<double>(last.ms - first.ms);
}

}  // namespace kiki::native::stern_download
