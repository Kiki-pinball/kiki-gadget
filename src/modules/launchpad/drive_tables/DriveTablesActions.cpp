#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "DriveTablesWindowDetail.h"
#include "modules/download_accounts/GoogleDriveFiles.h"
#include "platform/windows/CentralDataRoot.h"

#include "modules/updates/download/Download.h"
#include "modules/updates/download/WindowsHttpRequest.h"
#include "platform/windows/dialogs/Notice.h"

#include <shellapi.h>

#include <filesystem>
#include <utility>
#include <system_error>

namespace kiki::native::drive_tables {
namespace {

/* Everything a download worker needs, copied out of the window state so
 * the thread never reads it. */
struct DownloadJob {
    std::wstring tableFileId;
    google_drive::Log log;
    Transfer table;
    std::uint64_t expectedBytes = 0;  // 0 asks the worker to HEAD first
    std::vector<Transfer> companions;
};

bool ensureFolder(const std::wstring &folder, std::wstring *error) {
    std::error_code failure;
    std::filesystem::create_directories(std::filesystem::path(folder), failure);
    if (!failure) return true;
    *error = L"Kiki could not create the game folder " + folder + L": " +
             wide(failure.message());
    return false;
}

void fetchListing(WorkerPool *workers, HWND target, const std::wstring &folderId, SessionLog *logger,
                  SharedGameFolders initialFolders = {}) {
    auto job = [target, folderId, logger, initialFolders](const CancelToken &cancel) {
        auto result = std::make_unique<ListingResult>();
        result->folderId = folderId;
        const auto log = [logger](const std::wstring &line) { if (logger) logger->write(line); };
        try {
            if (initialFolders.valid()) {
                const auto &listing = initialFolders.get();
                if (cancel->load()) return;
                result->ok = listing.error.empty();
                result->entries = listing.folders;
                result->error = listing.error;
            } else {
                google_drive::Session account(centralDataRoot());
                bool needsSignIn = false;
                if (!account.account().signedIn)
                    result->error = L"Sign in through Options > Shared Library, then Retry.";
                else if (account.checkMembership(&result->error, &needsSignIn, log) && !cancel->load())
                    result->ok = google_drive::listGoogleFolder(folderId, &result->entries, &result->error, log);
                else
                    result->error = L"Could not verify access. Check Options > Shared Library.";
            }
        } catch (const std::exception &) {
            log(L"[drive-tables] Folder lookup failed unexpectedly.");
            result->ok = false;
            result->error = L"The folder lookup was interrupted. Try again.";
        }
        if (!cancel->load()) postResult(target, kListingReady, 0, std::move(result));
    };
    try {
        workers->run(std::move(job));
    } catch (const std::system_error &) {
        auto result = std::make_unique<ListingResult>();
        result->folderId = folderId;
        result->error = L"Could not start the folder lookup. Try again.";
        postResult(target, kListingReady, 0, std::move(result));
    }
}

/* Companions land through a staging sibling that is renamed over any
 * existing copy only once the whole file arrived, so a failed transfer
 * never leaves a half-written .ini or .vbs beside the table. */
bool fetchCompanion(const Transfer &companion, const CancelToken &cancel,
                    std::wstring *error, const google_drive::Log &log) {
    const std::wstring staging = companion.destination + L".kiki-download";
    DeleteFileW(staging.c_str());
    std::uint64_t bytes = 0;
    const auto progress = [&cancel](std::uint64_t) { return !cancel->load(); };
    if (!google_drive::googleFileSize(companion.fileId, &bytes, error, log) || bytes > kCompanionByteLimit) return false;
    ResumableDownloadResult result;
    if (!google_drive::downloadGoogleFile(companion.fileId, staging, bytes, &result, error, progress, log)) return false;
    if (MoveFileExW(staging.c_str(), companion.destination.c_str(),
                    MOVEFILE_REPLACE_EXISTING))
        return true;
    DeleteFileW(staging.c_str());
    *error = L"Windows could not move " + companion.name + L" into place.";
    return false;
}

void runDownload(const DownloadJob &job, HWND target, const CancelToken &cancel) {
    auto result = std::make_unique<DownloadResult>();
    result->tableFileId = job.tableFileId;
    result->installedPath = job.table.destination;
    std::uint64_t expectedBytes = job.expectedBytes;
    if (!expectedBytes) {
        /* The row's HEAD had not answered yet; ask now and let the window
         * learn the size at the same time. */
        std::wstring error;
        if (!google_drive::googleFileSize(job.tableFileId, &expectedBytes, &error, job.log)) {
            result->error = L"Kiki could not read the table's size from Google "
                            L"Drive, so the download cannot be verified: " + error;
            postResult(target, kDownloadFinished, 0, std::move(result));
            return;
        }
        auto size = std::make_unique<SizeResult>();
        size->fileId = job.tableFileId;
        size->ok = true;
        size->bytes = expectedBytes;
        postResult(target, kSizeReady, 0, std::move(size));
    }
    stern_download::ProgressThrottle throttle;
    const auto progress = [&](std::uint64_t done) {
        /* Returning false keeps the .part so a later attempt resumes. */
        if (cancel->load()) return false;
        if (throttle.shouldPost(done, expectedBytes, GetTickCount64()))
            postResult(target, kDownloadProgress, 0,
                       std::make_unique<std::uint64_t>(done));
        return true;
    };
    ResumableDownloadResult transferred;
    result->ok = google_drive::downloadGoogleFile(job.tableFileId, job.table.destination, expectedBytes, &transferred, &result->error, progress, job.log);
    if (result->ok && transferred.bytes != expectedBytes) {
        /* The server answered with the promised total, yet the file on disk
         * is another size: not a table anyone should run. */
        DeleteFileW(job.table.destination.c_str());
        result->ok = false;
        result->error = L"The downloaded table is " + sizeText(transferred.bytes) +
                        L" but Google Drive reported " + sizeText(expectedBytes) +
                        L". The copy was discarded; try again.";
    }
    if (!result->ok) {
        result->cancelled = cancel->load();
        postResult(target, kDownloadFinished, 0, std::move(result));
        return;
    }
    for (const Transfer &companion : job.companions) {
        std::wstring error;
        if (fetchCompanion(companion, cancel, &error, job.log)) continue;
        result->missedCompanions.push_back(companion.name);
        if (cancel->load()) break;
    }
    result->cancelled = cancel->load();
    postResult(target, kDownloadFinished, 0, std::move(result));
}

std::wstring joinedNames(const std::vector<std::wstring> &names) {
    std::wstring text;
    for (const std::wstring &name : names) {
        if (!text.empty()) text += L", ";
        text += name;
    }
    return text;
}

}  // namespace

void State::retarget(const DriveTablesContext &next) {
    if (downloading) {
        /* The running download still belongs to the game it started for;
         * the new game takes over once it ends. */
        pendingContext = next;
        return;
    }
    applyContext(next);
}

void State::applyContext(const DriveTablesContext &next) {
    const bool sameGame = next.gameId == context.gameId &&
                          next.title == context.title &&
                          next.edition == context.edition &&
                          next.tableDirectory == context.tableDirectory;
    context = next;
    applyTheme();
    refreshGameLabel();
    refreshDestination();
    if (sameGame) {
        /* Only the current table (or palette) can have changed. */
        refreshRows();
        return;
    }
    folderChosenByUser = false;
    if (!rootLoaded) {
        if (!rootLoading) loadRoot();
        return;
    }
    selectMatchedFolder();
}

void State::loadRoot() {
    if (rootLoading) return;
    rootLoading = true;
    rootLoaded = false;
    folders.clear();
    selectedFolder = -1;
    fillFolders();
    rows.clear();
    loadingFolderId.clear();
    placeholder = L"Reading Kiki's Google Drive...";
    refreshRows();
    setNotice(L"", false);
    ShowWindow(GetDlgItem(window, IdRetry), SW_HIDE);
    // An explicit Retry reads a fresh listing.
    fetchListing(&workers, window, std::wstring(kKikiRootFolderId), context.log,
                 std::exchange(context.initialFolders, {}));
}

/* Picks the game's folder from the loaded root. No match is not a failure:
 * the dropdown keeps every game folder so the user can point at one. */
void State::selectMatchedFolder() {
    GameKey key;
    key.title = context.title;
    key.edition = context.edition;
    key.year = context.year;
    key.gameId = context.gameId;
    selectedFolder = bestFolderIndex(folders, key);
    folderChosenByUser = false;
    fillFolders();
    if (selectedFolder < 0) {
        loadingFolderId.clear();
        rows.clear();
        placeholder = L"No table selected.";
        refreshRows();
        setNotice(unmatchedFolderNotice(folders, key), false);
        ShowWindow(GetDlgItem(window, IdRetry), SW_SHOW);
        return;
    }
    setNotice(L"", false);
    loadFolder(selectedFolder);
}

void State::loadFolder(int index) {
    if (index < 0 || static_cast<std::size_t>(index) >= folders.size()) return;
    const DriveEntry &folder = folders[static_cast<std::size_t>(index)];
    loadingFolderId = folder.id;
    rows.clear();
    placeholder = L"Reading " + folder.name + L"...";
    refreshRows();
    ShowWindow(GetDlgItem(window, IdRetry), SW_HIDE);
    fetchListing(&workers, window, folder.id, context.log);
}

void State::listingReady(std::unique_ptr<ListingResult> result) {
    workers.reap();
    if (!result) return;
    if (context.log) context.log->write(std::wstring(L"[drive-tables] ") +
        (result->folderId == kKikiRootFolderId ? L"Root" : L"Folder") +
        (result->ok ? L" loaded, entries=" + std::to_wstring(result->entries.size()) : L" load failed."));
    if (result->folderId == kKikiRootFolderId) rootReady(*result);
    else folderReady(*result);
}

void State::rootReady(ListingResult &result) {
    rootLoading = false;
    if (result.ok) folders = gameFolders(result.entries);
    if (!result.ok) {
        placeholder = L"Kiki's Google Drive could not be read.";
        refreshRows();
        refreshFolderNote();
        setNotice(L"Kiki could not read Kiki's Google Drive: " + result.error,
                  true);
        ShowWindow(GetDlgItem(window, IdRetry), SW_SHOW);
        return;
    }
    rootLoaded = true;
    selectMatchedFolder();
}

void State::folderReady(ListingResult &result) {
    /* A folder the user has already moved on from. */
    if (result.folderId != loadingFolderId) return;
    loadingFolderId.clear();
    if (!result.ok) {
        placeholder = L"This folder could not be read.";
        refreshRows();
        setNotice(L"Kiki could not read this folder on Kiki's Google Drive: " +
                      result.error,
                  true);
        ShowWindow(GetDlgItem(window, IdRetry), SW_SHOW);
        return;
    }
    rows.clear();
    for (TableOffer &offer : tableOffers(result.entries)) {
        Row row;
        row.offer = std::move(offer);
        rows.push_back(std::move(row));
    }
    placeholder = rows.empty() ? L"This folder has no tables yet." : L"";
    refreshRows();
    if (rows.empty()) {
        setNotice(L"This shared folder has no tables yet. You can still download the ROM and use Run ROM.", false);
        return;
    }
    setNotice(L"", false);
}

void State::folderPicked() {
    const LRESULT index = SendMessageW(GetDlgItem(window, IdFolder),
                                       CB_GETCURSEL, 0, 0);
    if (index == CB_ERR || index < 0 ||
        static_cast<std::size_t>(index) >= folders.size() ||
        static_cast<int>(index) == selectedFolder)
        return;
    selectedFolder = static_cast<int>(index);
    folderChosenByUser = true;
    refreshFolderNote();
    setNotice(L"", false);
    loadFolder(selectedFolder);
}

void State::retryListing() {
    if (downloading) return;
    if (!rootLoaded || selectedFolder < 0) loadRoot();
    else if (selectedFolder >= 0) loadFolder(selectedFolder);
}

void State::queryVisibleSizes() {
    const HWND list = GetDlgItem(window, IdList);
    if (!list || rows.empty() || !IsWindowVisible(list)) return;
    RECT client{};
    GetClientRect(list, &client);
    const auto first = SendMessageW(list, LB_GETTOPINDEX, 0, 0);
    if (first == LB_ERR) return;
    for (std::size_t i = first; i < rows.size() && sizesRequested.size() < kMaxSizeQueries; ++i) {
        RECT bounds{};
        if (SendMessageW(list, LB_GETITEMRECT, i, reinterpret_cast<LPARAM>(&bounds)) == LB_ERR ||
            bounds.top >= client.bottom) break;
        requestSize(rows[i].offer.table.id);
    }
}

void State::requestSize(const std::wstring &fileId) {
    if (fileId.empty() || knownSizes.count(fileId) || sizesFailed.count(fileId) ||
        !sizesRequested.insert(fileId).second)
        return;
    try {
        workers.run([target = window, fileId, logger = context.log](const CancelToken &cancel) {
            if (cancel->load()) return;
            auto result = std::make_unique<SizeResult>();
            result->fileId = fileId;
            result->backgroundQuery = true;
            try {
                std::wstring error;
                result->ok = google_drive::googleFileSize(fileId, &result->bytes, &error,
                    [logger](const std::wstring &line) { if (logger) logger->write(line); });
            } catch (const std::exception &) {
                if (logger) logger->write(L"[drive-tables] Size lookup failed unexpectedly.");
            }
            if (!cancel->load()) postResult(target, kSizeReady, 0, std::move(result));
        });
    } catch (const std::system_error &) {
        sizesRequested.erase(fileId);
        sizesFailed.insert(fileId);
        if (context.log) context.log->write(L"[drive-tables] Could not start size lookup.");
    }
}

void State::sizeReady(std::unique_ptr<SizeResult> result) {
    workers.reap();
    if (!result) return;
    if (result->backgroundQuery) sizesRequested.erase(result->fileId);
    if (result->ok) knownSizes[result->fileId] = result->bytes;
    else sizesFailed.insert(result->fileId);
    if (downloading && result->ok && result->fileId == downloadingFileId)
        downloadTotal = result->bytes;
    const HWND list = GetDlgItem(window, IdList);
    if (!list) return;
    for (std::size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].offer.table.id != result->fileId) continue;
        RECT bounds{};
        if (SendMessageW(list, LB_GETITEMRECT, i, reinterpret_cast<LPARAM>(&bounds)) != LB_ERR)
            InvalidateRect(list, &bounds, FALSE);
        if (selectedRow() == static_cast<int>(i)) refreshSelectionPanel();
        break;
    }
    if (result->backgroundQuery) queryVisibleSizes();
}

void State::runPrimaryAction() {
    const PrimaryButton primary = primaryButton();
    if (!primary.enabled) return;
    const Row *row = selectedRowInfo();
    switch (primary.action) {
        case PrimaryAction::Cancel:
            cancelDownload();
            return;
        case PrimaryAction::Download:
        case PrimaryAction::Resume:
            if (row) startDownload(*row);
            return;
        case PrimaryAction::UseInstalled:
            /* Already in the game folder under Drive's name; recording it
             * is all that is left. */
            if (row) handOverTable(destinationFor(row->offer.table));
            return;
        case PrimaryAction::Continue: {
            const auto continueSetup = context.onContinue;
            const auto path = row ? destinationFor(row->offer.table) : std::wstring();
            if (continueSetup && !path.empty()) {
                continueSetup(path);
                PostMessageW(window, WM_CLOSE, 0, 0);
            }
            return;
        }
        case PrimaryAction::None:
            return;
    }
}

void State::startDownload(const Row &row) {
    if (downloading || context.tableDirectory.empty()) return;
    std::wstring error;
    if (!ensureFolder(context.tableDirectory, &error)) {
        setNotice(error, true);
        return;
    }
    DownloadJob job;
    job.tableFileId = row.offer.table.id;
    SessionLog *logger = context.log;
    job.log = [logger](const std::wstring &line) { if (logger) logger->write(line); };
    job.table = {destinationFor(row.offer.table), row.offer.table.name, row.offer.table.id};
    const auto size = knownSizes.find(row.offer.table.id);
    if (size != knownSizes.end()) job.expectedBytes = size->second;

    /* Companions already in the folder are the user's files until they say
     * otherwise; No keeps them and fetches only what is missing. */
    std::vector<Transfer> existing;
    for (const DriveEntry &companion : row.offer.companions) {
        // Companions must share the downloaded table's local stem, including
        // any disambiguation suffix assigned to duplicate Drive names.
        auto destination = std::filesystem::path(job.table.destination);
        destination.replace_extension(companion.name.substr(companion.name.rfind(L'.')));
        Transfer transfer{destination.wstring(), companion.name, companion.id};
        if (regularFile(transfer.destination)) existing.push_back(transfer);
        else job.companions.push_back(transfer);
    }
    if (!existing.empty()) {
        std::vector<std::wstring> names;
        for (const Transfer &transfer : existing) names.push_back(transfer.name);
        const std::wstring question =
            L"These files already exist beside the table:\r\n\r\n" +
            joinedNames(names) + L"\r\n\r\nin " + displayPath(context.tableDirectory) +
            L"\r\n\r\nReplace them with the copies from Kiki's Google Drive? "
            L"No keeps your files and downloads only the table.";
        const int answer = notice::show(window, question.c_str(),
                                        L"Replace existing files",
                                        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2);
        if (answer == IDYES)
            job.companions.insert(job.companions.end(), existing.begin(),
                                  existing.end());
    }

    downloading = true;
    downloadingName = row.offer.table.name;
    downloadingFileId = row.offer.table.id;
    downloadedBytes = row.partialBytes;
    downloadTotal = job.expectedBytes;
    transferRate.reset();
    refreshActions();
    setNotice(L"", false);
    setStatus(L"Downloading " + downloadingName +
              L": connecting to Google Drive...");
    if (context.reportStatus)
        context.reportStatus(L"Downloading " + downloadingName +
                             L" from Kiki's Google Drive.");
    InvalidateRect(window, nullptr, FALSE);

    HWND target = window;
    downloadCancel = workers.run([job, target](const CancelToken &cancel) {
        runDownload(job, target, cancel);
    });
}

void State::cancelDownload() {
    if (!downloading || !downloadCancel) return;
    downloadCancel->store(true);
    /* The worker notices at its next chunk; until then the button stays
     * off so a second click cannot start anything. */
    EnableWindow(GetDlgItem(window, IdPrimary), FALSE);
    setStatus(L"Cancelling... the partial file is kept so the download can "
              L"resume later.");
}

void State::downloadProgressed(std::uint64_t bytes) {
    if (!downloading || (downloadCancel && downloadCancel->load())) return;
    downloadedBytes = bytes;
    transferRate.sample(bytes, GetTickCount64());
    std::wstring text = L"Downloading " + downloadingName + L": " + sizeText(bytes);
    if (downloadTotal) text += L" of " + sizeText(downloadTotal);
    const double rate = transferRate.bytesPerSecond();
    if (rate > 0)
        text += L" (" + sizeText(static_cast<std::uint64_t>(rate)) + L"/s)";
    setStatus(text);
    const RECT bar = progressBarRect();
    InvalidateRect(window, &bar, FALSE);
}

void State::downloadFinished(std::unique_ptr<DownloadResult> result) {
    downloading = false;
    downloadCancel.reset();
    downloadingFileId.clear();
    workers.reap();
    InvalidateRect(window, nullptr, FALSE);
    /* Refresh local availability and partial progress, keeping the row selected. */
    refreshRows();
    if (result) {
        selectRowById(result->tableFileId);
        refreshActions();
        if (result->ok) {
            std::wstring summary = L"Table installed. Choose Continue in Gadget for the next step.";
            if (!result->missedCompanions.empty())
                summary += L" Could not fetch " +
                           joinedNames(result->missedCompanions) + L".";
            setStatus(summary);
            setNotice(result->missedCompanions.empty()
                          ? std::wstring()
                          : L"The table is installed, but these companions did "
                            L"not arrive: " + joinedNames(result->missedCompanions) +
                            L". Download again to fetch them.",
                      !result->missedCompanions.empty());
            if (context.reportStatus) context.reportStatus(summary);
            handOverTable(result->installedPath);
        } else if (result->cancelled) {
            setStatus(L"Download paused.");
            setNotice(L"The partial file is kept; Resume download continues "
                      L"where it stopped.",
                      false);
        } else {
            refreshDestination();
            setNotice(result->error, true);
        }
    } else {
        refreshDestination();
    }
    if (pendingContext) {
        const DriveTablesContext next = *pendingContext;
        pendingContext.reset();
        applyContext(next);
    }
}

void State::handOverTable(const std::wstring &path) {
    /* Copied first: the app may show this window again from inside the
     * callback, which replaces the context that holds it. */
    const auto ready = context.onTableInstalled;
    if (ready && !ready(path)) {
        setNotice(L"The table downloaded but could not be selected in Gadget. Check the selected game and try Use this table again.", true);
        return;
    }
    /* The app now treats this as the game's table; the row says so
     * without waiting for the next retarget. */
    context.currentTableFile = path;
    refreshRows();
    if (context.onContinue)
        setStatus(L"Table installed. Choose Continue in Gadget, then use the highlighted VPX button.");
}

/* The selected game folder, or the Drive root while no folder is chosen so
 * the user can browse for one. */
void State::openInBrowser() {
    const bool folderSelected =
        selectedFolder >= 0 &&
        static_cast<std::size_t>(selectedFolder) < folders.size();
    const std::wstring url = folderPageUrl(
        folderSelected
            ? std::wstring_view(folders[static_cast<std::size_t>(selectedFolder)].id)
            : kKikiRootFolderId);
    const auto outcome = ShellExecuteW(window, L"open", url.c_str(), nullptr,
                                       nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(outcome) <= 32)
        setNotice(L"Windows could not open the browser. Page: " + url, true);
}

}  // namespace kiki::native::drive_tables
