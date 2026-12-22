#pragma once

#include "../../game_library/stern/SternGameCode.h"

#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

/* HWND-free planning for ROM downloads: turns the embedded SD-image
 * catalog plus the late-loaded runtime's machine-profile inventory into the
 * rows the download window shows, decides what each row's badges, notice
 * and primary button say, and names where a download lands. Every decision
 * the window makes that does not need a window handle lives here so it can
 * be tested without one. */
namespace kiki::native::stern_download {

// Stern's public download storage. Downloading from it on a user click is
// the one deliberate exception to the Stern host block in SternHostPolicy.h.
inline constexpr std::wstring_view kDownloadHost = L"f002.backblazeb2.com";

// Free space required before a download starts, as a multiple of the ZIP:
// the archive itself, the expanded raw image, and the finished ROM set.
inline constexpr std::uint64_t kFreeSpaceMultiplier = 3;

/* Whether the installed runtime can run an image. The two unsupported
 * shapes read differently to a user: a version the runtime has not caught
 * up with, or an edition nobody wrote a profile for. */
enum class Support { Supported, NewerThanProfile, NoProfile, InstallableSystem };

struct SternDownloadChoice {
    /* The catalog row to download. Premium and LE share one file (Stern
     * names it *_le and Kiki profiles it as GAME_LE), so catalog rows that
     * share a URL collapse into one choice. Its image is the row that
     * carries a Kiki profile id, the LE row when both do, so the landing
     * folder and the suggested table name follow the LE image. */
    const stern::SdImage *image = nullptr;
    // Every catalog edition token the file covers, Pro/Premium/LE order.
    std::vector<std::wstring> editions;
    std::wstring displayName;  // "Foo Fighters Premium/LE"
    Support support = Support::NoProfile;
    bool supported() const { return support == Support::Supported || support == Support::InstallableSystem; }
    bool coversEdition(std::wstring_view edition) const;
};

/* One choice per distinct download file, ordered by title (alphabetically),
 * newest version, then Pro before Premium/LE. A file is supported when any
 * of its rows runs on the installed runtime. */
std::vector<SternDownloadChoice> planDownloadChoices(
    const std::vector<stern::SdImage> &catalog,
    const std::vector<std::wstring> &supportedProfileIds);

/* Keep every current link for the newest version per game and platform, but
 * never offer an older release for ordinary download. */
std::vector<SternDownloadChoice> latestDownloadChoices(
    const std::vector<SternDownloadChoice> &choices);

// Independent offers share transfer planning without entering Stern's catalog
// or inventing a Stern machine profile. A downloadable system is not a gameplay gate.
std::vector<SternDownloadChoice> independentChoices();
bool usesIndependentPackage(const stern::SdImage &image);
bool usesDriveOnlyPackage(const stern::SdImage &image);

// An empty request leaves ordinary downloads unchanged; conversion requires
// both the directory and exact release, independently of runtime support filters.
bool matchesRequestedRelease(const stern::SdImage &image,
                             std::wstring_view gameDirectory,
                             std::wstring_view version);

/* Choices whose title contains `titleQuery` (case- and accent-insensitive).
 * An empty query keeps every choice. */
std::vector<SternDownloadChoice> matchingChoices(
    const std::vector<SternDownloadChoice> &choices,
    std::wstring_view titleQuery);

enum class SupportFilter { Supported, Unsupported, All };
// Premium and LE are one edition class: they share the file and the profile.
enum class EditionFilter { All, Pro, PremiumLE };
// Catalog grouping only; a manufacturer selection does not imply one runtime.
enum class PlatformFilter { All, Spike2, AdditionalCard, FirstSystem };
struct SystemOffer {
    int order;
    stern::SdImage image;
    std::string system;
    std::wstring label, website, notice, publisher;
};
const std::vector<SystemOffer> &systemOffers();
const SystemOffer *systemOffer(const stern::SdImage &image);
PlatformFilter platformFor(std::wstring_view platform);
bool systemFilter(PlatformFilter filter);
bool driveOnlyFilter(PlatformFilter filter);

/* The window's live filters. Applying them keeps the planning order. */
struct ChoiceFilter {
    std::wstring titleQuery;
    SupportFilter support = SupportFilter::Supported;
    EditionFilter edition = EditionFilter::All;
    PlatformFilter platform = PlatformFilter::All;
};

std::vector<SternDownloadChoice> filterChoices(
    const std::vector<SternDownloadChoice> &choices,
    const ChoiceFilter &filter);

// Canonical ZIP name for member offers, publisher name for other downloads.
std::wstring downloadFileName(const stern::SdImage &image);
std::wstring downloadFileNameForTransfer(const stern::SdImage &image,
                                         bool preferKikiDrive);
// A member can receive this game as a ready-made ROM set. Other SPIKE
// downloads are images that the installer writes to a ROM set locally.
bool usesRomSet(const stern::SdImage &image);
bool romSetAvailable(const stern::SdImage &image);
// Existing optional system adapters still use these names for their checks.
inline bool usesRomPackage(const stern::SdImage &image) { return usesRomSet(image); }
inline bool romPackageAvailable(const stern::SdImage &image) { return romSetAvailable(image); }

/* The Spike game directory in this image (games/<dir> in the root),
 * from Stern's own file name. It is the identity an extracted root reports,
 * and the runtime's profile inventory keys game_dir_name the same way, so
 * this is what maps a root back to its profile when the profile's name
 * differs from the game's (BEATLES_DIAMOND runs games/beatles). */
using stern::imageGameDirectory;

/* How a chosen transfer actually moves bytes. Everything on Kiki's Google
 * Drive goes through the Shared Library file service, which only builds
 * configured with KIKI_LIBRARY_HOST include; the Drive left
 * link-sharing on 2026-09-11, so a public drive.usercontent.google.com URL
 * answers with Google's sign-in page instead of the file. Only Stern's own
 * CDN and verified original publisher packages are fetched directly. */
enum class TransferMethod {
    SternDirect,          // image.url on Stern's CDN, anonymous
    DriveGatewayImage,    // image.driveFileId through the Kiki gateway
    DriveGatewayPackage,  // image.packageDriveFileId through the Kiki gateway
    PublisherPackage,     // original publisher URL, exact size and SHA-256
};
TransferMethod transferMethod(const stern::SdImage &image, bool fromKikiDrive);
inline bool isPackageTransfer(TransferMethod method) {
    return method == TransferMethod::DriveGatewayPackage || method == TransferMethod::PublisherPackage;
}
std::uint64_t downloadBytesForTransfer(const stern::SdImage &image,
                                       bool preferKikiDrive);

// The discovery root may be a previous table's images folder. It never owns downloads.
inline std::wstring downloadRoot(const std::wstring &sharedImages, const std::wstring &tables,
                                 const std::wstring &cache) {
    if (!sharedImages.empty()) return sharedImages;
    return tables.empty() ? cache : tables;
}

// <libraryRoot>\downloads
std::wstring downloadsFolder(const std::wstring &libraryRoot);

// <libraryRoot>\downloads\<downloadFileName>
std::wstring downloadDestination(const std::wstring &libraryRoot,
                                 const stern::SdImage &image);
std::wstring downloadDestinationForTransfer(const std::wstring &libraryRoot,
                                             const stern::SdImage &image,
                                             bool preferKikiDrive);

/* The provisional landing leaf for this image's game root, in the workspace
 * convention <gameid>-<version>. The installer verifies the real identity. */
std::wstring landingLeaf(const stern::SdImage &image);

// A folder-friendly name for the game, "Foo Fighters LE".
std::wstring folderDisplayName(const stern::SdImage &image);

// Decimal gigabytes with one fraction digit, "4.7"; bytes of 0 give "0.0".
std::wstring gigabytesText(std::uint64_t bytes);

// Dotted numeric comparison: negative, zero, or positive like strcmp.
int compareVersions(std::wstring_view left, std::wstring_view right);

/* A release can have multiple sources. A byte-identical mirror and a
 * separately verified game package have different transfer requirements.
 * The independent game package has verified Drive and original-publisher sources.
 * Filenames, byte counts and verification must follow the selected transfer. */
struct TransferPlan {
    std::wstring url;
    std::wstring host;
    std::wstring sourceName;  // Drive, Stern, or the original publisher
    bool fromKikiDrive = false;
    bool mirrorMissing = false;  // Drive was asked for but has no copy
    std::wstring unavailableReason;
};

TransferPlan planTransfer(const stern::SdImage &image, bool preferKikiDrive);

/* What already sits in the downloads folder for an image, measured by the
 * window on its own thread and cached per row. */
struct LocalCopy {
    bool downloaded = false;        // a local file exists, pending verification on use
    std::uint64_t partialBytes = 0; // size of <destination>.part, 0 when none
    bool installed = false;         // matching game and release in the library
};

/* The two lines a list row prints: the title with its editions, and the
 * version, card size and download size underneath. */
struct RowText {
    std::wstring title;   // "Godzilla LE"
    std::wstring detail;  // "v1.16.0 · 8G card · 5.8 GB"
};

RowText rowText(const SternDownloadChoice &choice, bool preferKikiDrive = false);

/* Badges are pills at the row's right edge. The tone picks the pill's
 * colours: accent for good news, warning for something that will not run,
 * neutral for plain facts. */
enum class BadgeTone { Accent, Warning, Neutral };

struct RowBadge {
    std::wstring label;
    BadgeTone tone = BadgeTone::Neutral;
};

std::vector<RowBadge> rowBadges(const SternDownloadChoice &choice,
                                const LocalCopy &copy, bool preferKikiDrive = false);
BadgeTone rowTone(const SternDownloadChoice &choice, bool preferKikiDrive);

/* Free space on the download volume. Unknown (the volume could not be
 * measured) never blocks a download; the extractor re-checks with real
 * numbers later. */
struct FreeSpace {
    bool known = false;
    std::uint64_t bytes = 0;
};

std::uint64_t requiredFreeBytes(std::uint64_t archiveBytes);
bool enoughFreeSpace(std::uint64_t archiveBytes, const FreeSpace &free);

// "Saves to D:\Tables\downloads · 120.4 GB free"
std::wstring destinationLine(const std::wstring &libraryRoot,
                             const FreeSpace &free);

// "Catalog captured 2026-08-30 · 97 downloads · from Stern"
std::wstring catalogLine(std::wstring_view capturedUtc, std::size_t downloads,
                         std::wstring_view sourceTitle);

/* The inline notice under the list for the selected row: the warnings the
 * old consent dialogs carried, in one line. Empty text when there is
 * nothing to say. */
struct RowNotice {
    std::wstring text;
    bool warning = false;  // painted amber
};

// Shared inline/modal warning. Empty for Drive packages and images without a matching card reader.
RowNotice sternImageWarning(const stern::SdImage &image, const TransferPlan &transfer);

RowNotice rowNotice(const SternDownloadChoice &choice,
                    const TransferPlan &transfer, const LocalCopy &copy,
                    const FreeSpace &free);

/* What the primary button does and says. */
enum class PrimaryAction {
    None,            // nothing selected or the list is not ready yet
    Download,
    ResumeDownload,
    InstallDownloadedCopy,
    UseInstalledGame,
    CancelDownload,  // a download is running
};

struct PrimaryButton {
    PrimaryAction action = PrimaryAction::None;
    std::wstring label;
    bool enabled = false;
};

struct PrimaryInputs {
    bool choicesReady = false;
    bool rowSelected = false;
    bool downloading = false;
    std::uint64_t archiveBytes = 0;
    LocalCopy copy;
    FreeSpace free;
    bool installedGame = false; // Recheck against a fresh library snapshot before reuse.
};

PrimaryButton primaryButtonFor(const PrimaryInputs &inputs);

// "Downloading x.zip: 1.2 of 4.7 GB (12.3 MB/s)"
std::wstring progressText(const std::wstring &fileName, std::uint64_t done,
                          std::uint64_t total, double bytesPerSecond);

/* Every 64 KiB chunk reports; the window only needs a few updates a second
 * and the final byte count must always get through. */
struct ProgressThrottle {
    static constexpr std::uint64_t kIntervalMs = 250;
    std::uint64_t lastPostMs = 0;
    bool posted = false;

    bool shouldPost(std::uint64_t done, std::uint64_t total,
                    std::uint64_t nowMs);
};

/* Bytes per second over a rolling window of recent samples, so the readout
 * follows the current speed rather than the whole transfer's average. */
class TransferRate {
public:
    static constexpr std::uint64_t kWindowMs = 5000;

    void sample(std::uint64_t bytes, std::uint64_t nowMs);
    void reset();
    double bytesPerSecond() const;

private:
    struct Sample {
        std::uint64_t bytes;
        std::uint64_t ms;
    };
    std::deque<Sample> samples_;
};

}  // namespace kiki::native::stern_download
