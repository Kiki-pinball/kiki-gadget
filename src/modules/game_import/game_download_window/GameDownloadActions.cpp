#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "platform/windows/dialogs/Notice.h"
#include "GameDownloadWindowDetail.h"
#include "modules/download_accounts/GoogleDriveFiles.h"
#include "modules/game_import/archive/rom_set/RomSet.h"
#include "modules/game_import/extraction/RomSetInstallation.h"
#include "modules/game_import/extraction/RomSetStage.h"
#include "platform/windows/CentralDataRoot.h"

#include "modules/game_library/stern/SternGameCode.h"
#include "modules/runtime/host/RuntimeHost.h"
#include "modules/updates/download/Download.h"
#include "modules/updates/download/DownloadResume.h"
#include "modules/updates/download/WindowsHttpRequest.h"
#include "platform/windows/dialogs/ChoiceDialog.h"

#include <shellapi.h>

#include <filesystem>
#include <utility>

namespace kiki::native::game_download_window {
namespace {

namespace plan = game_download;

bool ensureFolder(const std::wstring &folder, std::wstring *error) {
    std::error_code failure;
    std::filesystem::create_directories(std::filesystem::path(folder), failure);
    if (!failure) {
        return true;
    }
    *error = L"Kiki could not create the downloads folder " + folder + L": " + wide(failure.message());
    return false;
}

// Never promote a filename hit into an installer input. A publisher refresh
// can add an image without pins, in which case only its own HEAD can fill them.
std::shared_ptr<const VerifiedLocalDownload> checkLocalCopy(const GameDownloadOffer &image,
                                                            const std::wstring &path,
                                                            const CancelToken &cancel, std::wstring *error) {
    if (plan::usesIndependentPackage(image)) {
        return verifyLocalDownload(path, image.packageBytes, DownloadChecksum::Sha256, image.packageSha256,
                                   *cancel, error);
    }
    if (image.secure || image.platform != L"spike2" || plan::usesRomSet(image)) {
        *error = L"This release requires a fresh download.";
        return {};
    }
    auto bytes = image.bytes;
    auto digest = image.sha1Hex;
    if (!bytes || digest.empty()) {
        download_detail::ResourceInfo info;
        if (cancel->load()) {
            return {};
        }
        if (image.url.empty() || !download_detail::probeResource(image.url, &info, error) ||
            (bytes && info.contentLength && bytes != info.contentLength) ||
            (!digest.empty() && !info.sha1Hex.empty() &&
             !download_detail::sameHexDigest(digest, info.sha1Hex))) {
            *error = L"Cannot confirm this release with Stern. Retry when online.";
            return {};
        }
        if (!bytes) {
            bytes = info.contentLength;
        }
        if (digest.empty()) {
            digest = info.sha1Hex;
        }
    }
    return verifyLocalDownload(path, bytes, DownloadChecksum::Sha1, digest, *cancel, error);
}

// A fresh directory owns the entire transfer. There is no resume or
// cache reuse across members. Only the verified, personalized ZIP survives.
bool downloadMemberRomSet(HWND target, const GameDownloadOffer &image, const std::wstring &account, bool legacy,
                          const CancelToken &cancel, const DownloadProgress &progress,
                          DownloadResult *result) {
    const std::filesystem::path targetPath(result->archive);
    rom_set_install::stage::VerificationDirectory folder;
    if (!folder.reserve(targetPath.parent_path(), &result->error, targetPath.stem().wstring())) {
        return false;
    }
    const wchar_t *archiveName;
    if (legacy) {
        archiveName = L"source.kiki-rom";
    } else {
        archiveName = L"source.zip";
    }
    const auto source = (folder.path / (archiveName)).wstring();
    rom_set_install::stage::TemporaryImage cleanup{source};
    const auto sameAccount = [&] {
        const auto current = google_drive::Session(centralDataRoot()).account();
        if (current.signedIn && current.name == account) {
            return true;
        }
        result->error = L"The signed-in account changed. Refresh the list and download again.";
        return false;
    };
    if (cancel->load() || !sameAccount()) {
        return false;
    }
    if (!google_drive::downloadVerifiedGoogleRomSet(
            image.packageDriveFileId, source, plan::downloadBytesForTransfer(image, true),
            image.packageSha256, &result->error, progress,
            [&](const std::wstring &path, std::string *hash, std::wstring *why) {
                PostMessageW(target, kRomSetProgress, 101, 0);
                return rom_set::memberSourceSha256(path, hash, why, [&] { return cancel->load(); });
            }) ||
        !sameAccount()) {
        return false;
    }
    const rom_set_install::MemberTransfer member{utf8(stern::imageGameDirectory(image)), utf8(image.version)};
    rom_set_install::Result installed;
    if (!rom_set_install::installFromArchive(
            source, folder.path.wstring(), &installed, &result->error,
            [&](const extract::Progress &step) {
                PostMessageW(target, kRomSetProgress, step.percent, 0);
                return !cancel->load() && (step.percent != 99 || sameAccount());
            },
            &member)) {
        return false;
    }
    result->archive = installed.setPath;
    return true;
}

} // namespace

void State::retarget(const GameDownloadContext &next) {
    const bool wasUpdate = !context.updateGameId.empty();
    context = next;
    if (wasUpdate && context.updateGameId.empty()) {
        platformFilter = plan::PlatformFilter::All;
    }
    if (!context.matchingGameDirectory.empty() || !context.updateGameId.empty()) {
        preferKikiDrive = context.preferKikiDrive && allowedFiles.hasDownloads();
        editionFilter = plan::EditionFilter::All;
        platformFilter = updatePlatform(context.updateGameId);
        SetWindowTextW(GetDlgItem(window, IdSearch), L"");
    }
    applyTheme();
    rebuildPlatforms();
    refreshFilters();
    refreshCatalogNote();
    refreshDestination();
    // An update can replace the runtime in place without changing its path.
    if (!downloading) {
        probeRuntimeProfiles();
    }
    checkDownloadGrants(true);
    InvalidateRect(window, nullptr, FALSE);
}

void State::checkDownloadGrants(bool force) {
    const auto identity = google_drive::Session(centralDataRoot()).account();
    if (grantLookup.busy() && !force && downloadAccount == identity.name &&
        downloadSignedIn == identity.signedIn) {
        return;
    }
    downloadAccount = identity.name;
    downloadSignedIn = identity.signedIn;
    allowedFiles = {};
    allowedSystems = {};
    preferKikiDrive = false;
    planChoices();
    rebuildPlatforms();
    refreshFilters();
    refreshCatalogNote();
    refreshRows();
    if (!identity.signedIn) {
        grantLookup.cancel();
        return;
    }
    grantLookup.request([identity](const auto &cancel) {
        DownloadGrants grants;
        google_drive::Session session(centralDataRoot());
        std::wstring error;
        bool needsSignIn = false;
        if (!session.checkMembership(&error, &needsSignIn) || cancel) {
            return grants;
        }
        grants.files = google_drive::gameFiles(session);
        if (cancel) {
            return DownloadGrants{};
        }
        grants.systems = google_drive::systemGrants(session);
        if (cancel || session.account().name != identity.name) {
            return DownloadGrants{};
        }
        return grants;
    });
    SetTimer(window, 741, 250, nullptr);
    InvalidateRect(GetDlgItem(window, IdList), nullptr, FALSE);
}

void State::downloadGrantsArrived() {
    const auto identity = google_drive::Session(centralDataRoot()).account();
    if (identity.name != downloadAccount || identity.signedIn != downloadSignedIn) {
        checkDownloadGrants(true);
        return;
    }
    std::unique_ptr<DownloadGrants> grants;
    try {
        grants = grantLookup.take();
        if (!grants) {
            if (!grantLookup.busy()) {
                KillTimer(window, 741);
            }
            return;
        }
    } catch (const std::exception &) {
        // Keep the publisher catalog usable without account access.
    }
    KillTimer(window, 741);
    if (!grants) {
        return;
    }
    allowedFiles = std::move(grants->files);
    allowedSystems = std::move(grants->systems);
    preferKikiDrive = context.preferKikiDrive && allowedFiles.hasDownloads();
    planChoices();
    rebuildPlatforms();
    refreshFilters();
    refreshCatalogNote();
    refreshRows();
}

void State::probeRuntimeProfiles() {
    choicesReady = false;
    profiles.clear();
    if (probing) {
        return;
    }
    probing = true;
    probedRuntimePath = context.runtimeLibraryPath;
    setNotice({});
    /* Which catalog versions will run is a property of the installed
     * runtime, so its profile inventory is read rather than guessed from
     * the catalog's capture-time knowledge. Loading the DLL takes a
     * moment, hence the worker. */
    HWND target = window;
    const std::wstring runtimePath = context.runtimeLibraryPath;
    workers.run([target, runtimePath](const CancelToken &) {
        auto result = std::make_unique<ProbeResult>();
        result->ok = kiki::native::probeRuntimeProfiles(runtimePath, &result->profiles, &result->error);
        postResult(target, kChoicesReady, 0, std::move(result));
    });
}

void State::choicesArrived(std::unique_ptr<ProbeResult> result) {
    probing = false;
    workers.reap();
    if (probedRuntimePath != context.runtimeLibraryPath) {
        probeRuntimeProfiles();
        return;
    }
    if (result && result->ok) {
        profiles = std::move(result->profiles);
    }
    choicesReady = true;
    planChoices();
    refreshCatalogNote();
    refreshRows();
    if (plan::systemFilter(platformFilter)) {
        return;
    }
    if (!rows.empty() && selectedRow() < 0) {
        SendMessageW(GetDlgItem(window, IdList), LB_SETCURSEL, 0, 0);
        refreshSelection();
    }
}

void State::checkSternManifest() {
    if (checkingStern || downloading) {
        return;
    }
    checkingStern = true;
    refreshActions();
    setStatus(L"Checking Stern's public SD-card releases...");
    HWND target = window;
    std::wstring cache;
    if (context.paths) {
        cache = context.paths->cacheDirectory;
    } else {
        cache = std::wstring{};
    }
    workers.run([target, cache](const CancelToken &) {
        auto result = std::make_unique<SternManifestResult>();
        result->ok = stern_manifest::fetchSdCards(&result->images, &result->error, cache);
        postResult(target, kSternManifestReady, 0, std::move(result));
    });
}

void State::checkSelectedPublisher() {
    if (downloading || checkingStern) {
        return;
    }
    if (plan::systemFilter(platformFilter)) {
        const auto *choice = selectedChoice();
        for (const auto &offer : plan::systemOffers()) {
            if (plan::platformFor(offer.image.platform) != platformFilter || !allowsDownload(offer.image)) {
                continue;
            }
            if (choice && choice->image != &offer.image) {
                continue;
            }
            ShellExecuteW(window, L"open", offer.website.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            break;
        }
        return;
    }
    checkSternManifest();
}

void State::sternManifestArrived(std::unique_ptr<SternManifestResult> result) {
    checkingStern = false;
    workers.reap();
    if (!result || !result->ok) {
        setStatus(L"");
        std::wstring errorMessage;
        if (result) {
            errorMessage = result->error;
        } else {
            errorMessage = L"Stern release check did not return a result.";
        }
        setNotice({errorMessage, true});
        refreshActions();
        return;
    }
    releases = std::move(result->images);
    sternManifestLoaded = true;
    planChoices();
    rebuildPlatforms();
    refreshFilters();
    refreshCatalogNote();
    refreshRows();
    setStatus(L"Stern releases checked.");
}

plan::PrimaryInputs State::primaryInputs() const {
    plan::PrimaryInputs inputs;
    inputs.choicesReady = choicesReady || plan::systemFilter(platformFilter);
    inputs.downloading = downloading;
    inputs.free = freeSpace;
    if (!context.matchingGameDirectory.empty() && !context.onArchiveReady) {
        return inputs;
    }
    const int row = selectedRow();
    if (row >= 0) {
        const auto &image = *rows[static_cast<std::size_t>(row)].image;
        if (!allowsDownload(image) || !plan::planTransfer(image, preferKikiDrive).unavailableReason.empty()) {
            return inputs;
        }
        inputs.rowSelected = true;
        inputs.archiveBytes = plan::downloadBytesForTransfer(image, preferKikiDrive);
        inputs.copy = rowCopies[static_cast<std::size_t>(row)];
        inputs.installedGame = inputs.copy.installed && context.onInstalledGame &&
                               context.updateGameId.empty() && context.matchingGameDirectory.empty() &&
                               !rows[static_cast<std::size_t>(row)].runtimeProfileId.empty();
    }
    return inputs;
}

void State::runPrimaryAction() {
    const plan::PrimaryButton primary = plan::primaryButtonFor(primaryInputs());
    if (!primary.enabled || checkingStern) {
        return;
    }
    if (primary.action == plan::PrimaryAction::CancelDownload) {
        cancelDownload();
        return;
    }
    // An owned dialog pumps account and catalog updates. Keep the exact
    // selected release alive, and never switch accounts or sources mid-action.
    const auto *selected = selectedChoice();
    if (!selected || !selected->image) {
        return;
    }
    GameDownloadChoice choice = *selected;
    const auto image = *selected->image;
    choice.image = &image;
    if (primary.action == plan::PrimaryAction::UseInstalledGame) {
        auto reuse = context.onInstalledGame;
        if (reuse && reuse(choice.runtimeProfileId)) {
            PostMessageW(window, WM_CLOSE, 0, 0);
        } else {
            setNotice({L"Finish current work, then select the installed game in the library.", true});
        }
        return;
    }
    const auto account = downloadAccount;
    const bool drive = preferKikiDrive;
    if (!confirmSternImage(choice) || account != downloadAccount || drive != preferKikiDrive) {
        return;
    }
    switch (primary.action) {
        case plan::PrimaryAction::Download:
        case plan::PrimaryAction::ResumeDownload:
            startDownload(choice);
            return;
        case plan::PrimaryAction::InstallDownloadedCopy:
            startDownload(choice, true);
            return;
        case plan::PrimaryAction::UseInstalledGame:
        case plan::PrimaryAction::CancelDownload:
        case plan::PrimaryAction::None:
            return;
    }
}

void State::startDownload(const GameDownloadChoice &choice, bool localCopy) {
    if (downloading) {
        return;
    }
    const auto accountName = downloadAccount;
    const GameDownloadOffer &image = *choice.image;
    if (localCopy && plan::usesRomSet(image)) {
        setNotice({L"This ROM set requires a fresh download.", true});
        return;
    }
    const std::wstring destination =
        plan::downloadDestinationForTransfer(context.libraryRoot, image, preferKikiDrive);
    std::wstring error;
    if (!localCopy && !ensureFolder(plan::downloadsFolder(context.libraryRoot), &error)) {
        setNotice({error, true});
        return;
    }
    const plan::TransferPlan transfer = plan::planTransfer(image, preferKikiDrive);
    if (!transfer.unavailableReason.empty()) {
        setNotice({transfer.unavailableReason, true});
        return;
    }

    downloading = true;
    verifyingLocalCopy = localCopy;
    downloadingFileName = plan::downloadFileNameForTransfer(image, preferKikiDrive);
    downloadedBytes = primaryInputs().copy.partialBytes;
    transferRate.reset();
    refreshActions();
    if (localCopy) {
        setStatus(L"Verifying local copy of " + downloadingFileName + L"...");
    } else {
        setStatus(L"Downloading " + downloadingFileName + L": connecting to " + transfer.host + L"...");
        if (context.reportStatus) {
            context.reportStatus(L"Downloading " + downloadingFileName + L" from " + transfer.sourceName +
                                 L".");
        }
    }
    InvalidateRect(window, nullptr, FALSE);

    HWND target = window;
    const std::wstring url = transfer.url;
    const std::uint64_t expectedBytes = plan::downloadBytesForTransfer(image, preferKikiDrive);
    downloadingTotalBytes = expectedBytes;
    const std::string expectedSha1 = image.sha1Hex;
    const bool fromKikiDrive = transfer.fromKikiDrive;
    const auto imagePointer = std::make_shared<const GameDownloadOffer>(image);
    downloadCancel = workers.run([target, url, destination, expectedBytes, expectedSha1, fromKikiDrive,
                                  imagePointer, accountName, localCopy](const CancelToken &cancel) {
        auto result = std::make_unique<DownloadResult>();
        result->image = imagePointer;
        result->archive = destination;
        result->fromKikiDrive = fromKikiDrive;
        result->accountName = accountName;
        const auto finish = [&] {
            result->cancelled = cancel->load();
            if (result->ok && fromKikiDrive && !result->cancelled) {
                const auto account = google_drive::Session(centralDataRoot()).account();
                if (!account.signedIn || account.name != accountName) {
                    result->ok = false;
                    result->error = L"The signed-in account changed. Refresh the list and try again.";
                }
            }
            postResult(target, kDownloadFinished, 0, std::move(result));
        };
        if (cancel->load()) {
            finish();
            return;
        }
        bool legacySource = false;
        if (fromKikiDrive && !plan::usesIndependentPackage(*imagePointer)) {
            google_drive::Session session(centralDataRoot());
            const auto files = google_drive::gameFiles(session);
            bool permitted;
            if (plan::usesRomSet(*imagePointer)) {
                permitted = session.account().name == accountName &&
                            files.allowsRomSet(imagePointer->gameId, imagePointer->version,
                                               imagePointer->packageDriveFileId, imagePointer->packageBytes,
                                               imagePointer->packageSha256);
            } else {
                permitted =
                    files.allowsFile(imagePointer->driveFileId, imagePointer->bytes, imagePointer->sha1Hex);
            }
            if (const auto *offer = files.romSet(imagePointer->gameId, imagePointer->version)) {
                legacySource = offer->legacy;
            }
            if (!permitted || !files.verified || session.account().name != accountName) {
                result->error = L"This shared download is no longer available. Refresh the list.";
                finish();
                return;
            }
        }
        if (plan::usesIndependentPackage(*imagePointer)) {
            google_drive::Session session(centralDataRoot());
            if (!google_drive::gameFiles(session).allowsFile(imagePointer->packageDriveFileId,
                                                             imagePointer->packageBytes,
                                                             imagePointer->packageSha256) ||
                !google_drive::systemGrants(session).allows(downloadSystem(*imagePointer))) {
                result->error = L"This shared download is no longer available. Refresh the list.";
                finish();
                return;
            }
        }
        if (cancel->load()) {
            finish();
            return;
        }
        if (localCopy) {
            result->verifiedCopy = checkLocalCopy(*imagePointer, destination, cancel, &result->error);
            result->ok = static_cast<bool>(result->verifiedCopy);
            finish();
            return;
        }
        plan::ProgressThrottle throttle;
        const auto progress = [&](std::uint64_t done) {
            /* Returning false keeps the .part so a later attempt resumes. */
            if (cancel->load()) {
                return false;
            }
            if (throttle.shouldPost(done, expectedBytes, GetTickCount64())) {
                postResult(target, kDownloadProgress, 0, std::make_unique<std::uint64_t>(done));
            }
            return true;
        };
        ResumableDownloadResult verified;
        switch (plan::transferMethod(*imagePointer, fromKikiDrive)) {
            case plan::TransferMethod::PublisherPackage:
                result->ok = downloadVerifiedFile(url, destination, expectedBytes,
                                                  imagePointer->packageSha256, &result->error, progress);
                break;
            case plan::TransferMethod::DriveGatewayPackage:
                if (plan::usesRomSet(*imagePointer)) {
                    result->ok = downloadMemberRomSet(target, *imagePointer, accountName, legacySource,
                                                      cancel, progress, result.get());
                    break;
                }
                result->ok = google_drive::downloadVerifiedGoogleFile(
                    imagePointer->packageDriveFileId, destination, expectedBytes, imagePointer->packageSha256,
                    &result->error, progress);
                break;
            case plan::TransferMethod::DriveGatewayImage:
                /* The gateway verifies Drive's own checksum of the mirror
                 * copy; Stern's catalog SHA-1 must also match, or the mirror
                 * holds something other than Stern's file. */
                result->ok =
                    google_drive::downloadGoogleFile(imagePointer->driveFileId, destination, expectedBytes,
                                                     &verified, &result->error, progress);
                if (result->ok && !expectedSha1.empty() &&
                    !download_detail::sameHexDigest(verified.sha1Hex, expectedSha1)) {
                    DeleteFileW(destination.c_str());
                    result->ok = false;
                    result->error = L"The mirror copy does not match Stern's "
                                    L"official SHA-1 for this image. Uncheck \"Use Kiki's "
                                    L"Google Drive\" to download Stern's original.";
                }
                break;
            case plan::TransferMethod::SternDirect:
                result->ok = downloadResumableFile(url, destination, expectedBytes, expectedSha1, &verified,
                                                   &result->error, progress, {}, {}, cancel.get());
                break;
        }
        finish();
    });
}

void State::cancelDownload() {
    if (!downloading || !downloadCancel) {
        return;
    }
    downloadCancel->store(true);
    /* The worker notices at its next chunk; until then the button stays
     * off so a second click cannot start anything. */
    EnableWindow(GetDlgItem(window, IdPrimary), FALSE);
    if (verifyingLocalCopy) {
        setStatus(L"Cancelling verification. The local file will be kept.");
        return;
    }
    const auto *choice = selectedChoice();
    const bool package =
        choice && plan::isPackageTransfer(plan::transferMethod(
                      *choice->image, plan::planTransfer(*choice->image, preferKikiDrive).fromKikiDrive));
    const wchar_t *message;
    if (package) {
        message = L"Cancelling package download... incomplete package data will be removed.";
    } else {
        message = L"Cancelling... the partial file is kept so the download can resume later.";
    }
    setStatus(message);
}

void State::downloadProgressed(std::uint64_t bytes) {
    if (!downloading || (downloadCancel && downloadCancel->load())) {
        return;
    }
    downloadedBytes = bytes;
    transferRate.sample(bytes, GetTickCount64());
    setStatus(
        plan::progressText(downloadingFileName, bytes, downloadingTotalBytes, transferRate.bytesPerSecond()));
    const RECT bar = progressBarRect();
    InvalidateRect(window, &bar, FALSE);
}

void State::downloadFinished(std::unique_ptr<DownloadResult> result) {
    // Cancel may have been clicked after the worker posted a successful result.
    const bool cancelled = downloadCancel && downloadCancel->load();
    const bool localCopy = verifyingLocalCopy;
    verifyingLocalCopy = false;
    downloading = false;
    downloadCancel.reset();
    downloadingTotalBytes = 0;
    workers.reap();
    InvalidateRect(window, nullptr, FALSE);
    if (!result) {
        refreshRows();
        return;
    }
    /* Re-measuring the rows turns the row's badge into "Downloaded" or
     * "Partial x GB" and keeps it selected. */
    refreshRows();
    for (const auto &row : rows) {
        const auto &image = *result->image;
        if (row.image->gameId == image.gameId && row.image->version == image.version &&
            row.image->platform == image.platform && row.image->url == image.url) {
            selectImage(row.image);
            break;
        }
    }
    refreshSelection();
    refreshDestination();
    const std::wstring fileName = plan::downloadFileNameForTransfer(*result->image, result->fromKikiDrive);
    if (cancelled || result->cancelled) {
        if (localCopy || result->ok) {
            setStatus(L"Cancelled.");
            setNotice({L"The file was kept. Installation did not start.", false});
        } else {
            const bool package =
                plan::isPackageTransfer(plan::transferMethod(*result->image, result->fromKikiDrive));
            const wchar_t *message;
            if (package) {
                message = L"Download cancelled.";
            } else {
                message = L"Download paused.";
            }
            setStatus(message);
            std::wstring retryAdvice;
            if (package) {
                retryAdvice = L"Retry the download when you are ready.";
            } else {
                retryAdvice = L"Resume the partial download when you are ready.";
            }
            setNotice({retryAdvice, false});
        }
        return;
    }
    if (result->ok && result->fromKikiDrive &&
        (!downloadSignedIn || downloadAccount != result->accountName || !allowsDownload(*result->image))) {
        setStatus(L"");
        setNotice({L"Access changed. Refresh the list and try again.", true});
        return;
    }
    if (result->ok && (!localCopy || result->verifiedCopy)) {
        setStatus(L"Verified " + fileName + L".");
        if (context.reportStatus) {
            std::wstring statusPrefix;
            if (localCopy) {
                statusPrefix = L"Verified local copy of ";
            } else {
                statusPrefix = L"Downloaded and verified ";
            }
            context.reportStatus((statusPrefix) + fileName + L".");
        }
        handOverArchive(*result->image, result->archive);
        return;
    }
    setStatus(L"");
    if (localCopy) {
        setNotice({result->error + L" The local file was left unchanged.", true});
        return;
    }
    std::wstring advice;
    if (plan::isPackageTransfer(plan::transferMethod(*result->image, result->fromKikiDrive))) {
        advice = L"  Refresh the list and try again.";
    } else {
        advice = L"  A partial file resumes where it stopped when you try again.";
    }
    if (result->fromKikiDrive && !plan::usesRomSet(*result->image) &&
        !plan::usesDriveOnlyPackage(*result->image)) {
        advice += L"  Uncheck \"Use Kiki's Google Drive\" to try the original publisher's download.";
    }
    setNotice({result->error + advice, true});
}

void State::handOverArchive(const GameDownloadOffer &image, const std::wstring &archive) {
    // A callback can retarget or close this window while presenting app UI.
    // Keep its request alive independently, and consume conversion before calling.
    const auto ready = context.onArchiveReady;
    if (!ready) {
        return;
    }
    const auto requestedGame = context.matchingGameDirectory;
    const auto requestedVersion = context.matchingVersion;
    const HWND target = window;
    if (!requestedGame.empty()) {
        context.onArchiveReady = {};
        refreshActions();
    }
    const bool accepted = ready(archive, plan::folderDisplayName(image), plan::landingLeaf(image));
    if (accepted || requestedGame.empty()) {
        return;
    }
    auto *current = reinterpret_cast<State *>(GetWindowLongPtrW(target, GWLP_USERDATA));
    if (current != this || current->context.onArchiveReady ||
        current->context.matchingGameDirectory != requestedGame ||
        current->context.matchingVersion != requestedVersion) {
        return;
    }
    // A download finishing during play remains ready to convert after the game
    // stops. Never restore it over a newer request or replay an accepted queue.
    current->context.onArchiveReady = ready;
    current->setNotice({L"The verified image is ready. When you have finished the running game or other "
                        L"work, choose Convert with this image to retry.",
                        false});
    current->refreshActions();
}

void State::openDownloadsFolder() {
    const std::wstring folder = plan::downloadsFolder(context.libraryRoot);
    std::wstring error;
    if (!ensureFolder(folder, &error)) {
        setNotice({error, true});
        return;
    }
    const auto outcome = ShellExecuteW(window, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(outcome) <= 32) {
        setNotice({L"Windows could not open " + folder + L".", true});
    }
}

void State::setUseKikiDrive(bool useDrive) {
    if (downloading) {
        refreshFilters();
        return;
    }
    preferKikiDrive = useDrive && allowedFiles.hasDownloads();
    rebuildPlatforms();
    refreshFilters();
    refreshCatalogNote();
    refreshDestination();
    setStatus(L"");
    refreshRows();
}

bool State::confirmSternImage(const GameDownloadChoice &choice) {
    const auto transfer = plan::planTransfer(*choice.image, preferKikiDrive);
    const auto warning = plan::sternImageWarning(*choice.image, transfer);
    if (warning.text.empty()) {
        return true;
    }
    const bool packageAvailable =
        plan::romSetAvailable(*choice.image) &&
        allowedFiles.allowsRomSet(choice.image->gameId, choice.image->version,
                                  choice.image->packageDriveFileId, choice.image->packageBytes,
                                  choice.image->packageSha256);
    const wchar_t *question;
    if (packageAvailable) {
        question = L"Use a ROM set for this game?";
    } else {
        question = L"Download from Stern?";
    }
    const wchar_t *actionLabel;
    if (packageAvailable) {
        actionLabel = L"Show the ROM set (recommended)";
    } else {
        actionLabel = L"Back to downloads";
    }
    const wchar_t *actionDetail;
    if (packageAvailable) {
        actionDetail = L"Switch to Google Drive and keep this release selected.";
    } else {
        actionDetail = L"Return to the list without downloading.";
    }
    const int selected =
        choice::show(window, L"Game download", question,
                     choice.displayName + L" v" + choice.image->version + L"\r\n\r\n" + warning.text,
                     {{1, actionLabel, actionDetail},
                      {2, L"Use Stern's SD-card image", L"Continue with the selected Stern image."}},
                     1, tool_theme::dialogForPalette(context.launchpadPalette));
    if (selected == 1 && packageAvailable) {
        setUseKikiDrive(true);
    }
    return selected == 2;
}

} // namespace kiki::native::game_download_window
