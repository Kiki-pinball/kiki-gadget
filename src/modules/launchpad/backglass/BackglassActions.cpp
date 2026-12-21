#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "BackglassWindowDetail.h"
#include "modules/vpx/companion_files/CompanionFiles.h"

#include "modules/game_import/archive/rar/Rar.h"
#include "BackglassInstall.h"
#include "RomSource.h"
#include "TopperSource.h"
#include "modules/game_library/paths/NearbyFolder.h"
#include "modules/updates/installation/FrontendMaintenance.h"
#include "platform/windows/CentralDataRoot.h"
#include "platform/windows/dialogs/ChoiceDialog.h"
#include "platform/windows/dialogs/Notice.h"

#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <fstream>

namespace kiki::native::backglass {
namespace {

/* Progress posts are throttled to whole percent steps (or 512 KB when the
 * size is unknown) so a large full-DMD backglass does not flood the
 * message queue with one post per 64 KB chunk. */
struct ProgressThrottle {
    WPARAM lastPercent = static_cast<WPARAM>(-2);
    std::uint64_t lastBucket = static_cast<std::uint64_t>(-1);

    bool shouldPost(std::uint64_t done, std::uint64_t total, WPARAM *percent) {
        if (total) {
            *percent = static_cast<WPARAM>(std::min<std::uint64_t>(100, done * 100 / total));
            if (*percent == lastPercent) return false;
            lastPercent = *percent;
            return true;
        }
        *percent = static_cast<WPARAM>(-1);
        const std::uint64_t bucket = done / (512 * 1024);
        if (bucket == lastBucket) return false;
        lastBucket = bucket;
        return true;
    }
};

std::wstring downloadsFolder() {
    PWSTR folder = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &folder)))
        return {};
    std::wstring result(folder);
    CoTaskMemFree(folder);
    return result;
}

std::wstring downloadStagingPath(const std::wstring &fileId) {
    const std::wstring root = centralDataRoot();
    if (root.empty()) return {};
    const std::wstring folder =
        joinPath(joinPath(root, L"cache"), L"backglass-downloads");
    std::error_code ignored;
    std::filesystem::create_directories(std::filesystem::path(folder), ignored);
    std::wstring safeId;
    for (wchar_t character : fileId)
        safeId.push_back(std::iswalnum(character) ? character : L'_');
    return joinPath(folder, safeId + L"-" +
                                std::to_wstring(GetCurrentProcessId()) + L"-" +
                                std::to_wstring(GetTickCount64()) +
                                L".download");
}

/* Downloads may have generic or misleading server filenames. Inspect their
 * signature before handing the file to the path-based installer. */
std::wstring typedDownloadPath(const std::wstring &downloadedPath,
                               const std::wstring &serverFileName) {
    std::ifstream input(std::filesystem::path(downloadedPath), std::ios::binary);
    std::string leading(4096, '\0');
    input.read(leading.data(), static_cast<std::streamsize>(leading.size()));
    leading.resize(static_cast<std::size_t>(input.gcount()));
    input.close();
    const std::wstring typed = downloadedPath +
        backglassDownloadExtension(leading, serverFileName);
    DeleteFileW(typed.c_str());
    return MoveFileExW(downloadedPath.c_str(), typed.c_str(),
                       MOVEFILE_REPLACE_EXISTING)
        ? typed : downloadedPath;
}

std::wstring editText(HWND control) {
    const int length = GetWindowTextLengthW(control);
    std::wstring text(static_cast<std::size_t>(length) + 1, L'\0');
    GetWindowTextW(control, text.data(), length + 1);
    text.resize(static_cast<std::size_t>(length));
    return text;
}

std::wstring trimmed(const std::wstring &text) {
    const std::size_t first = text.find_first_not_of(L" \t\r\n");
    if (first == std::wstring::npos) return {};
    const std::size_t last = text.find_last_not_of(L" \t\r\n");
    return text.substr(first, last - first + 1);
}

/* "catalog cached today" or the cache's date, and why it may be behind. */
std::wstring cacheNoteFor(const LoadReport &report) {
    if (!report.fromCache) return L"Spreadsheet refreshed";
    return L"Cached " + report.cachedOn + L" (refresh unavailable)";
}

}  // namespace

void State::retarget(const BackglassContext &next) {
    if (downloading || signingIn) {
        setMessage(L"Finish or cancel the current operation before switching tables.");
        return;
    }
    if (signInVisible) {
        showSignInPanel(false);
        pendingDownloadFileId.clear();
    }
    const bool sameGame = next.tablePath == context.tablePath &&
        next.sternTitle == context.sternTitle && next.edition == context.edition &&
        next.year == context.year && next.kind == context.kind &&
        next.romName == context.romName && next.requestedRomName == context.requestedRomName;
    context = next;
    feedbackSource.reset();
    browserSource.reset();
    declinedFeedback.clear();
    loadFeedback();
    applyTheme();
    applyMediaKind(*this);
    SetWindowTextW(window, headerTitle().c_str());
    refreshInstalledStatus();
    if (!sameGame) {
        /* A search typed for the previous game does not carry over; the
         * new game starts from its own list. */
        setSearchText(L"");
        /* The Drive listing is the whole library and does not depend on the
         * game, so it is filtered again rather than fetched again;
         * refreshOptions does that itself once the spreadsheet is in. */
        if (databaseLoaded) {
            refreshOptions(true);
        } else {
            refreshTranslites();
            fillOptions();
        }
    }
    InvalidateRect(window, nullptr, FALSE);
}

std::wstring State::searchText() const {
    return editText(GetDlgItem(window, IdSearch));
}

void State::setSearchText(const std::wstring &text) {
    settingSearchText = true;
    SetWindowTextW(GetDlgItem(window, IdSearch), text.c_str());
    settingSearchText = false;
    /* Whatever the user was mid-typing is superseded by this text. */
    KillTimer(window, kSearchTimer);
}

void State::scheduleSearch() {
    if (settingSearchText) return;
    /* Before the database arrives there is nothing to search; databaseReady
     * reads the box then. */
    if (!databaseLoaded) return;
    SetTimer(window, kSearchTimer, kSearchDebounceMs, nullptr);
}

void State::refreshOptions(bool seedWhenEmpty) {
    KillTimer(window, kSearchTimer);
    searchKeywords = trimmed(searchText());
    searchSeeded = false;
    const std::wstring title = context.sternTitle.empty()
        ? context.gameDisplayName : context.sternTitle;
    if (searchMode()) {
        options = mediaSearchOptions(*this, searchKeywords);
    } else {
        options = mediaOptionsForGame(*this, title);
        /* Nothing under this name: search for the title's core, so a
         * backglass filed under another spelling still turns up. */
        const std::wstring seed = searchSeed(title);
        if (options.empty() && seedWhenEmpty && !seed.empty()) {
            setSearchText(seed);
            searchKeywords = seed;
            searchSeeded = true;
            options = mediaSearchOptions(*this, seed);
        }
    }
    /* The Kiki rows answer the same search the spreadsheet rows do, so a
     * typed query never leaves another game's art sitting above its
     * results. */
    refreshTranslites();
    fillOptions();
    refreshCatalogNote();
    if (rowCount() > 0) {
        refreshSelectionMessage();
        requestSelectedPageDetails();
        return;
    }
    setMessage(searchMode()
        ? std::wstring(L"Nothing matches. You can still install a file you downloaded yourself.")
        : L"No " + std::wstring(mediaNoun(context.kind, false)) +
              L" listed for this game. You can still install a file you downloaded yourself.");
}

void State::loadDatabase() {
    if (databaseLoading || downloading || signingIn || signInVisible) return;
    databaseLoading = true;
    refreshActions();
    tool_chrome::setTextIfChanged(
        GetDlgItem(window, IdCatalogNote),
        L"Fetching the latest Virtual Pinball Spreadsheet...");
    HWND target = window;
    workers.run([target](const CancelToken &cancel) {
        auto result = std::make_unique<DatabaseResult>();
        result->ok = backglass::loadDatabase(
            &result->database, &result->report, &result->error,
            [cancel](std::uint64_t) { return !cancel->load(); });
        postResult(target, kDatabaseReady, 0, std::move(result));
    });
}

void State::databaseReady(std::unique_ptr<DatabaseResult> result) {
    databaseLoading = false;
    workers.reap();
    refreshActions();
    if (!result) return;
    if (!result->ok) {
        tool_chrome::setTextIfChanged(
            GetDlgItem(window, IdCatalogNote),
            (L"The spreadsheet is unavailable: " + result->error).c_str());
        return;
    }
    database = std::move(result->database);
    databaseLoaded = true;
    cacheNote = cacheNoteFor(result->report);
    refreshOptions(true);
}

void State::requestThumbnail(const std::wstring &url) {
    if (url.empty() || thumbnailsRequested.count(url)) return;
    thumbnailsRequested.insert(url);
    HWND target = window;
    workers.run([target, url](const CancelToken &cancel) {
        if (cancel->load()) return;
        std::wstring error;
        fetchThumbnail(url, &error);
        postResult(target, kThumbnailReady, 0, std::make_unique<std::wstring>(url));
    });
}

void State::thumbnailReady(const std::wstring &url) {
    workers.reap();
    thumbnailsFinished.insert(url);
    thumbnails.forget(url);
    InvalidateRect(GetDlgItem(window, IdOptions), nullptr, FALSE);
}

void State::downloadAndInstall() {
    const BackglassOption *option = selectedOption();
    if (!option || downloading || signingIn) return;
    if (context.tablePath.empty()) {
        setMessage(L"Select a table first.");
        return;
    }
    captureFeedback(*option);
    const auto provider = forum::providerForUrl(option->pageUrl);
    if (provider == forum::Provider::None) {
        setMessage(L"Download it from " + hostLabel(option->pageUrl) +
                   L" in your browser, then Install a downloaded file...");
        return;
    }
    if (session.provider() != provider) {
        SetWindowTextW(GetDlgItem(window, IdName), L"");
        SetWindowTextW(GetDlgItem(window, IdPassword), L"");
        session = forum::Session(centralDataRoot(), provider);
    }
    session.load();
    refreshAccount();
    if (!session.signedIn()) {
        pendingDownloadFileId = option->fileId;
        showSignInPanel(true);
        setMessage(std::wstring(forum::providerName(session.provider())) + L" serves downloads to signed-in members.");
        return;
    }
    startDownload(*option);
}

void State::startDownload(const BackglassOption &option, const std::wstring &selectedUrl,
                          forum::DownloadFlow flow) {
    /* A pack chooser or sign-in may land here with a URL this table
     * already downloaded; installing again would change nothing. */
    if (topperMode(*this) && reuseDownloadedTopper(*this, option, selectedUrl))
        return;
    const std::wstring destination = downloadStagingPath(option.fileId);
    if (destination.empty()) {
        setMessage(L"The Kiki data folder is unavailable.");
        return;
    }
    DeleteFileW(destination.c_str());
    downloading = true;
    refreshActions();
    setMessage(L"Downloading " + option.gameName + L"...");
    /* The worker gets its own copy of the session so the window can keep
     * reading the account state without a lock. */
    forum::Session worker(centralDataRoot(), forum::providerForUrl(option.pageUrl));
    worker.load();
    HWND target = window;
    const std::wstring pageUrl = selectedUrl.empty() ? option.pageUrl : selectedUrl;
    const std::wstring fileId = option.fileId;
    const std::wstring catalogSource = option.pageUrl;
    const auto logger = context.log;
    downloadCancel = workers.run([target, worker, pageUrl, fileId, catalogSource, destination, logger, flow = std::move(flow)](
                                     const CancelToken &cancel) mutable {
        auto result = std::make_unique<DownloadResult>();
        result->fileId = fileId;
        result->flow = std::move(flow);
        result->sourceUrl = pageUrl;
        result->catalogSource = catalogSource;
        result->downloadedPath = destination;
        ProgressThrottle throttle;
        result->ok = worker.downloadFile(
            pageUrl, destination, &result->serverFileName,
            [target, cancel, &throttle](std::uint64_t done, std::uint64_t total) {
                if (cancel->load()) return false;
                WPARAM percent = 0;
                if (!throttle.shouldPost(done, total, &percent)) return true;
                postResult(target, kDownloadProgress, percent,
                           std::make_unique<std::wstring>(
                               std::to_wstring(done / 1024) + L" KB" +
                               (total ? L" of " + std::to_wstring(total / 1024) + L" KB"
                                      : std::wstring())));
                return true;
            },
            &result->error, &result->choice,
            [logger](const std::wstring &line) { if (logger) logger->write(line); }, &result->flow);
        postResult(target, kDownloadFinished, 0, std::move(result));
    });
    CancelToken cancel = downloadCancel;
    progress.show(instance, window, downloadProgressTitle(context.kind),
                  context.launchpadPalette, [cancel, this]() {
                      cancel->store(true);
                      progress.disableCancel();
                  });
    progress.setIndeterminate(true);
    progress.setStatus(downloadProgressTitle(context.kind),
                       L"Contacting " + std::wstring(forum::providerName(session.provider())) + L"...");
}

void State::downloadFinished(std::unique_ptr<DownloadResult> result) {
    downloading = false;
    downloadCancel.reset();
    progress.close();
    workers.reap();
    refreshActions();
    if (!result) return;
    session.load();
    refreshAccount();
    if (result->choice.kind == forum::DownloadPage::Kind::External) {
        browserSource = feedbackSource;
        ShellExecuteW(window, L"open", result->choice.nextUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        setMessage(L"This file is hosted on MEGA. Download it in your browser, then choose Install a downloaded file.");
        return;
    }
    if (result->choice.kind == forum::DownloadPage::Kind::ChooseFile) {
        if (!feedbackSource || feedbackSource->fileId != result->fileId ||
            feedbackSource->pageUrl != result->catalogSource) {
            setMessage(L"The selected download is no longer available."); return;
        }
        const BackglassOption option = *feedbackSource;
        // The landing page may advertise an entire pack. Once its files are
        // known, keep the catalog summary accurate even after cancelling.
        pageDetails[option.pageUrl] = forum::downloadContentsLine(result->choice, {});
        std::vector<choice::Item> items;
        std::vector<std::wstring> names;
        for (std::size_t index = 0; index < result->choice.choices.size(); ++index) {
            const auto &asset = result->choice.choices[index];
            items.push_back({static_cast<int>(index) + 1, asset.name, asset.detail});
            names.push_back(asset.name);
        }
        downloading = true;
        refreshActions();
        /* Pack pages bundle many games' files; preselect this game's. */
        const int chosen = choice::show(window, L"Choose a download", L"Files offered by this download",
            L"Choose one file for " + gameLabel() + L". Only that file will be downloaded.\r\n"
            L"Catalog listing: " + option.gameName + L". Check the filename matches your game.", items,
            defaultDownloadChoice(names, context.sternTitle),
            tool_theme::dialogForPalette(context.launchpadPalette));
        downloading = false;
        refreshActions();
        if (chosen <= 0 || static_cast<std::size_t>(chosen) > result->choice.choices.size()) {
            refreshSelectionMessage(); return;
        }
        startDownload(option, result->choice.choices[static_cast<std::size_t>(chosen) - 1].url, std::move(result->flow));
        return;
    }
    if (!result->ok) {
        DeleteFileW(result->downloadedPath.c_str());
        setMessage(result->error);
        notice::show(window, result->error.c_str(),
                     downloadFailedTitle(context.kind), MB_OK | MB_ICONWARNING);
        /* A sign-in the site stopped honouring was cleared by the worker;
         * signing in again picks the same download back up. */
        if (!session.signedIn() && optionWithFileId(result->fileId)) {
            pendingDownloadFileId = result->fileId;
            showSignInPanel(true);
        }
        return;
    }
    if (topperMode(*this)) {
        finishTopperDownload(*this, result->downloadedPath,
                             result->serverFileName, result->sourceUrl, result->catalogSource);
        return;
    }
    if (romMode(*this)) {
        installRomSourceFile(*this, result->downloadedPath, result->serverFileName, true);
        return;
    }
    const std::wstring typed =
        typedDownloadPath(result->downloadedPath, result->serverFileName);
    installSource(typed, true, {result->sourceUrl, result->catalogSource});
}

void State::installFromFile() {
    if (topperMode(*this)) {
        /* Topper mode manages this game's files in one place. */
        openTopperManager(*this);
        return;
    }
    if (downloading || signingIn || context.tablePath.empty()) return;
    std::wstring path(32768, L'\0');
    // A downloaded file lives in Downloads; otherwise start beside the
    // table it belongs to.
    const std::wstring initial =
        nearby::folder({downloadsFolder(), context.tablePath});
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = window;
    dialog.lpstrFile = path.data();
    dialog.nMaxFile = static_cast<DWORD>(path.size());
    dialog.lpstrFilter = installFileDialogFilter(context.kind);
    dialog.lpstrTitle = installFileDialogTitle(context.kind);
    dialog.lpstrInitialDir = initial.empty() ? nullptr : initial.c_str();
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (!GetOpenFileNameW(&dialog)) return;
    confirmBrowserSource();
    if (romMode(*this)) {
        /* The picked name plays the server file name: the set itself, or a
         * bundle to take it from. */
        installRomSourceFile(*this, path.data(),
                             std::filesystem::path(path.data()).filename().wstring(), false);
        return;
    }
    installSource(path.data(), false, {{}, feedbackSource ? feedbackSource->pageUrl : L""});
}

void State::installSource(const std::wstring &sourcePath, bool deleteSourceAfter,
                          const media_installation::Source &source) {
    // Installation prompts pump window messages too; keep the table fixed until
    // the entire transaction, including replacement/member choices, has ended.
    InstallationGuard guard(*this);
    InstallOptions installOptions;
    installOptions.folderNamed = context.folderNamedCompanions;
    installOptions.source = source;
    std::wstring installed, error;
    if (rar::needsTool(sourcePath)) {
        if (notice::show(window, rar::downloadQuestion, L"RAR support",
                         MB_YESNO | MB_ICONQUESTION) != IDYES) {
            if (deleteSourceAfter) DeleteFileW(sourcePath.c_str());
            setMessage(L"RAR download cancelled. Extract the backglass manually to continue.");
            return;
        }
        setMessage(L"Downloading UnRAR from RARLAB...");
        if (!rar::installTool(&error)) {
            if (deleteSourceAfter) DeleteFileW(sourcePath.c_str());
            setMessage(error);
            notice::show(window, error.c_str(), L"RAR support", MB_OK | MB_ICONERROR);
            return;
        }
    }
    std::vector<std::string> members;
    bool done = false;
    while (!done) {
        const InstallOutcome outcome = installBackglass(
            sourcePath, context.tablePath, installOptions, &installed,
            &members, &error);
        switch (outcome) {
            case InstallOutcome::Installed:
                done = true;
                break;
            case InstallOutcome::DestinationExists: {
                const std::wstring question =
                    L"This table already has a backglass:\r\n\r\n" +
                    displayPath(installed) +
                    (companion_files::samePath(installed, companion_files::namedPath(context.tablePath,
                        companion_files::Kind::Backglass, companion_files::Mode::Shared))
                        ? L"\r\n\r\nThis folder-named backglass is shared by tables without their own backglass. Replace the shared file?"
                        : L"\r\n\r\nReplace it?");
                if (notice::show(window, question.c_str(), L"Replace backglass",
                                 MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) {
                    if (deleteSourceAfter) DeleteFileW(sourcePath.c_str());
                    setMessage(L"Kept the existing backglass.");
                    return;
                }
                installOptions.overwrite = true;
                break;
            }
            case InstallOutcome::ChooseMember: {
                std::vector<choice::Item> items;
                for (std::size_t index = 0; index < members.size(); ++index)
                    items.push_back({static_cast<int>(index) + 1,
                                     wide(members[index]), std::wstring()});
                const int chosen = choice::show(
                    window, L"Choose a backglass",
                    L"This archive holds several backglasses",
                    L"Pick the one to install for this table.", items, 1,
                    tool_theme::dialogForPalette(context.launchpadPalette));
                if (chosen == choice::kDismissed) {
                    if (deleteSourceAfter) DeleteFileW(sourcePath.c_str());
                    setMessage(L"No backglass was installed.");
                    return;
                }
                installOptions.archiveMember = members[static_cast<std::size_t>(chosen) - 1];
                break;
            }
            case InstallOutcome::Failed:
                if (deleteSourceAfter) DeleteFileW(sourcePath.c_str());
                setMessage(error);
                notice::show(window, error.c_str(), L"Backglass was not installed",
                             MB_OK | MB_ICONERROR);
                return;
        }
    }
    if (deleteSourceAfter) DeleteFileW(sourcePath.c_str());
    saveFeedback(installed, source.row);
    refreshInstalledStatus();
    const std::wstring summary = L"Installed " +
        std::filesystem::path(installed).filename().wstring() +
        L" and enabled the B2S plugin for this table.";
    setMessage(summary);
    if (context.reportStatus) context.reportStatus(summary);
}

void State::removeInstalledBackglass() {
    if (topperMode(*this)) {
        removeInstalledTopper(*this);
        return;
    }
    if (romMode(*this)) {
        removeInstalledRom(*this);
        return;
    }
    if (downloading || signingIn || installedPath.empty()) return;
    InstallationGuard guard(*this);
    const bool shared = companion_files::samePath(installedPath,
        companion_files::namedPath(context.tablePath, companion_files::Kind::Backglass,
                                   companion_files::Mode::Shared));
    const std::wstring question =
        L"Delete this backglass?\r\n\r\n" + displayPath(installedPath) +
        (shared ? L"\r\n\r\nThis removes the shared backglass for every table in this folder that has no individual backglass." : L"");
    if (notice::show(window, question.c_str(), L"Remove backglass",
                     MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES)
        return;
    std::wstring error;
    if (!removeBackglass(context.tablePath, &error)) {
        setMessage(error);
        notice::show(window, error.c_str(), L"Backglass was not removed",
                     MB_OK | MB_ICONERROR);
        return;
    }
    // Keep folder settings enabled for sibling tables, and retain a shared
    // backglass revealed by removing a table-specific override.
    const std::wstring ini = sidecarIniPathFor(context.tablePath);
    const bool sharedIni = companion_files::samePath(ini,
        companion_files::namedPath(context.tablePath, companion_files::Kind::Ini,
                                   companion_files::Mode::Shared));
    if (!sharedIni && !backglassInstalled(context.tablePath) && regularFile(ini))
        maintenance::setIniBoolean(ini, "Plugin.B2S", "Enable", false, nullptr);
    refreshInstalledStatus();
    const std::wstring summary = L"Removed the backglass for " +
        (context.gameDisplayName.empty() ? L"this table" : context.gameDisplayName) + L".";
    setMessage(summary);
    if (context.reportStatus) context.reportStatus(summary);
}

void State::showInstalledFileInExplorer() const {
    if (installedPath.empty()) return;
    const std::wstring arguments = L"/select,\"" + installedPath + L"\"";
    const auto result = ShellExecuteW(window, L"open", L"explorer.exe",
                                      arguments.c_str(), nullptr,
                                      SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32)
        setMessage(L"Windows could not open the folder of " +
                   displayPath(installedPath));
}

void State::openSelectedPage() {
    const BackglassOption *option = selectedOption();
    if (option && !option->pageUrl.empty()) {
        browserSource = *option;
        openInBrowser(option->pageUrl);
    }
}

void State::openSpreadsheet() const {
    openInBrowser(kVpsSpreadsheetUrl);
}

void State::openInBrowser(const std::wstring &url) const {
    const auto result = ShellExecuteW(window, L"open", url.c_str(), nullptr,
                                      nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(result) <= 32)
        setMessage(L"Windows could not open the browser. Page: " + url);
}

void State::beginSignIn() {
    if (signingIn || downloading) return;
    const std::wstring name = editText(GetDlgItem(window, IdName));
    const std::wstring password = editText(GetDlgItem(window, IdPassword));
    if (name.empty() || password.empty()) {
        setMessage(L"Enter your name or email and password.");
        SetFocus(GetDlgItem(window, name.empty() ? IdName : IdPassword));
        return;
    }
    signingIn = true;
    refreshActions();
    setMessage(L"Signing in to " + std::wstring(forum::providerName(session.provider())) + L"...");
    forum::Session worker = session;
    HWND target = window;
    SessionLog *log = context.log;
    workers.run([target, worker, name, password, log](const CancelToken &) mutable {
        auto result = std::make_unique<SignInResult>();
        result->ok = worker.signIn(name, password, &result->error,
            [log](const std::wstring &line) { if (log) log->write(line); });
        result->session = std::move(worker);
        postResult(target, kSignInFinished, 0, std::move(result));
    });
}

void State::signInFinished(std::unique_ptr<SignInResult> result) {
    signingIn = false;
    workers.reap();
    refreshActions();
    if (!result) return;
    if (!result->ok) {
        setMessage(result->error);
        std::wstring details = result->error;
        if (context.log && !context.log->path().empty())
            details += L"\n\nDiagnostic log: " + context.log->path();
        notice::show(window, details.c_str(), L"Forum sign-in failed", MB_OK | MB_ICONWARNING);
        SetFocus(GetDlgItem(window, IdPassword));
        return;
    }
    session = std::move(result->session);
    refreshAccount();
    showSignInPanel(false);
    setMessage(L"Signed in to " + std::wstring(forum::providerName(session.provider())) + L" as " + session.accountName() + L".");
    const std::wstring pending = pendingDownloadFileId;
    pendingDownloadFileId.clear();
    if (!pending.empty() && feedbackSource && feedbackSource->fileId == pending)
        startDownload(*feedbackSource);
}

void State::signOut() {
    if (signingIn || downloading) return;
    std::wstring error;
    if (!session.signOut(&error)) {
        setMessage(error);
        return;
    }
    refreshAccount();
    refreshActions();
    setMessage(L"Signed out of " + std::wstring(forum::providerName(session.provider())) + L".");
}

}  // namespace kiki::native::backglass
