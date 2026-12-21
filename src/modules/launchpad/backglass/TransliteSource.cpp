#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "BackglassWindowDetail.h"

#include "DirectB2sWriter.h"
#include "KikiDriveFetch.h"
#include "RomSource.h"
#include "TopperLibrary.h"
#include "TopperSource.h"
#include "TransliteImage.h"
#include "modules/download_accounts/GoogleDriveFiles.h"
#include "modules/download_accounts/DriveLibraryFolder.h"
#include "modules/launchpad/drive_tables/DriveFolderListing.h"
#include "platform/windows/CentralDataRoot.h"

#include <objbase.h>

#include <filesystem>
#include <fstream>

/* The Kiki library source: Kiki's own artwork on the shared Drive rather
 * than downloads from a forum. In Backglass mode that is the "_Backglass"
 * translite folder, turned into a .directb2s here; in Topper mode the same
 * machinery lists "_Topper" and TopperDriveSource.cpp installs its rows.
 * The fetch paths live in KikiDriveFetch.cpp, shared by both. */
namespace kiki::native::backglass {
namespace {

namespace fs = std::filesystem;
using kiki::native::drive_tables::kKikiRootFolderId;

/* The embedded preview's longest edge. */
constexpr unsigned kThumbnailEdge = 300;

}  // namespace

LibraryView State::libraryView() const {
    if (topperMode(*this)) return LibraryView::ThisGame;
    /* A seeded search is the tool's own spreadsheet fallback, not
     * something the user asked for, so the Kiki rows stay the game's. */
    if (searchMode() && !searchSeeded) return LibraryView::Search;
    return showAllTranslites ? LibraryView::Everything : LibraryView::ThisGame;
}

/* Says why the list is empty, since the row area would otherwise just be
 * blank and the folder itself may have loaded perfectly well. */
void State::explainEmptyTranslites() {
    if (!context.sharedAccess) return;
    // A Drive failure remains actionable even when spreadsheet rows are present.
    if (translitesLoading) { setMessage(L"Reading the Kiki Google Drive..."); return; }
    if (!transliteNote.empty()) { setMessage(transliteNote); return; }
    if (!translites.empty() || !options.empty()) return;
    if (!translitesLoaded) return;
    const std::wstring noun = mediaNoun(context.kind, false) +
                              std::wstring(L" art");
    switch (libraryView()) {
        case LibraryView::Search:
            setMessage(L"Nothing in the Kiki library or the spreadsheet "
                       L"matches '" + searchKeywords + L"'.");
            return;
        case LibraryView::Everything:
            setMessage(L"The Kiki Drive has no " + noun + L" yet.");
            return;
        case LibraryView::ThisGame:
            break;
    }
    if (topperMode(*this)) {
        setMessage(L"No topper is listed for this game.");
        return;
    }
    setMessage(L"Kiki has no " + noun + L" for this game yet. Show all "
               L"games to use another game's artwork.");
}

void State::loadTranslites() {
    /* ROM mode has no Drive library; a sign-in change must not start one. */
    if (!context.sharedAccess || !hasKikiMediaLibrary(context.kind) || translitesLoading || downloading || signingIn) return;
    translitesLoading = true;
    /* Which library folder the fetched listing belongs to; a retarget to
     * the other kind makes it stale. */
    translitesKind = context.kind;
    translitesSignedIn = google_drive::Session(centralDataRoot()).account().signedIn;
    // Retry completed previews, leaving any still-running worker alone.
    for (const auto &key : thumbnailsFinished) {
        thumbnailsRequested.erase(key);
        thumbnails.forget(key);
    }
    thumbnailsFinished.clear();
    transliteNote = L"Reading the Kiki Google Drive...";
    refreshActions();
    explainEmptyTranslites();
    HWND target = window;
    /* Every step is logged: this runs on a worker against a network folder,
     * so when the list comes back empty the log is the only place that can
     * say which step gave up. */
    SessionLog *logger = context.log;
    const auto note = [logger](const std::wstring &line) {
        if (logger) logger->write(L"[translite] " + line);
    };
    const std::wstring folderName(topperMode(*this) ? kTopperFolderName
                                                    : kTransliteFolderName);
    workers.run([target, note, folderName](const CancelToken &cancel) {
        auto result = std::make_unique<TransliteListing>();
        std::vector<DriveEntry> root;
        google_drive::Session account(centralDataRoot());
        note(std::wstring(L"signed in=") +
             (account.account().signedIn ? L"yes" : L"no"));
        if (listKikiDriveFolder(std::wstring(kKikiRootFolderId), &root,
                                &result->error, &result->needsSignIn)) {
            note(L"root listed, entries=" + std::to_wstring(root.size()));
            std::wstring folder;
            if (google_drive::findLibraryFolder(root, folderName,
                    [&](const auto &id, auto *entries, auto *error) {
                        return listKikiDriveFolder(id, entries, error, &result->needsSignIn);
                    }, &folder, &result->error)) {
                note(folderName + L" id=" + folder);
                result->ok = listKikiDriveFolder(folder, &result->files,
                                                 &result->error,
                                                 &result->needsSignIn);
                note(result->ok ? L"files=" + std::to_wstring(result->files.size())
                                : L"listing failed: " + result->error);
            }
        } else {
            note(L"root listing failed: " + result->error);
        }
        if (!cancel->load())
            postResult(target, kTranslitesReady, 0, std::move(result));
    });
}

void State::translitesReady(std::unique_ptr<TransliteListing> result) {
    translitesLoading = false;
    workers.reap();
    if (!result || !context.sharedAccess) return;
    /* A retarget to the other kind while this listing loaded makes it a
     * listing of the wrong folder; fetch the right one instead. */
    if (translitesKind != context.kind) {
        loadTranslites();
        return;
    }
    translitesLoaded = result->ok;
    transliteFiles = std::move(result->files);
    transliteNote = result->ok ? std::wstring() : result->error;
    refreshTranslites();
    fillOptions();
    explainEmptyTranslites();
    refreshActions();
    refreshTransliteAccount();
}

void State::refreshTransliteAccount() {
    if (!context.sharedAccess) return;
    if (translitesLoading || downloading || signingIn) return;
    const bool signedIn = google_drive::Session(centralDataRoot()).account().signedIn;
    if (signedIn != translitesSignedIn) loadTranslites();
}

void State::requestTransliteThumbnail(const std::wstring &fileId) {
    const std::wstring key = translitePreviewKey(fileId);
    if (!thumbnailsRequested.insert(key).second) return;
    HWND target = window;
    workers.run([target, fileId, key](const CancelToken &cancel) {
        if (cancel->load()) return;
        const std::wstring cached = thumbnailCachePath(key);
        std::error_code ignored;
        if (!cached.empty() && !fs::is_regular_file(fs::path(cached), ignored)) {
            const std::wstring artwork = kikiDriveTempPath(L".image");
            const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
            std::wstring error;
            if (!artwork.empty() && fetchKikiDriveFile(fileId, artwork,
                    kDriveArtworkByteLimit, &error,
                    [cancel](std::uint64_t) { return !cancel->load(); }))
                writeTranslitePreview(artwork, cached, &error,
                    [cancel]() { return cancel->load(); });
            removeKikiDriveTemp(artwork);
            if (com) CoUninitialize();
        }
        if (!cancel->load())
            postResult(target, kThumbnailReady, 0, std::make_unique<std::wstring>(key));
    });
}

void State::refreshTranslites() {
    if (topperMode(*this)) {
        translites = kikiTopperChoices(transliteFiles, context.gameId, context.kikiLedTopper);
        return;
    }
    if (!hasKikiMediaLibrary(context.kind)) {
        translites.clear();
        return;
    }
    /* The library is keyed by game family, so the per-game view lists only
     * the selected game's family. A game Kiki cannot identify has no
     * family and therefore gets nothing here rather than the whole folder:
     * every unidentified table used to be offered every game's art.
     * Everything is still one checkbox away, and a typed search reaches
     * the whole folder by keyword. */
    const LibraryView view = libraryView();
    switch (view) {
        case LibraryView::Search:
            translites = searchTranslites(transliteFiles, searchKeywords);
            break;
        case LibraryView::Everything:
            translites = allTranslites(transliteFiles);
            break;
        case LibraryView::ThisGame:
            translites = translitesFor(transliteFiles, context.gameId);
            break;
    }
    if (context.log)
        context.log->write(L"[translite] gameId=" +
                           (context.gameId.empty() ? std::wstring(L"(unknown)")
                                                   : context.gameId) +
                           L" family=" + familyOf(context.gameId) +
                           L" files=" + std::to_wstring(transliteFiles.size()) +
                           L" showing=" + std::to_wstring(translites.size()) +
                           (view == LibraryView::Everything ? L" (all)"
                            : view == LibraryView::Search
                                ? L" (search '" + searchKeywords + L"')"
                                : L" (this game)"));
}

void State::installSelectedTranslite() {
    /* A topper row is media for the topper installers, not a backglass to
     * build; TopperDriveSource.cpp owns that flow. */
    if (topperMode(*this)) {
        installSelectedTopperFromDrive(*this);
        return;
    }
    const TransliteOption *option = selectedTranslite();
    if (!option || downloading || signingIn) return;
    if (context.tablePath.empty()) {
        setMessage(L"Select a table first.");
        return;
    }
    downloading = true;
    refreshActions();
    setMessage(L"Fetching " + option->file.name + L"...");

    HWND target = window;
    const std::wstring fileId = option->file.id;
    const std::wstring fileName = option->file.name;
    /* What B2S shows for the glass. The table filename is what it is found
     * by, so this is only a label. */
    const std::wstring documentName =
        context.gameId.empty() ? option->family : context.gameId;
    downloadCancel = workers.run([target, fileId, fileName, documentName](const CancelToken &cancel) {
        auto result = std::make_unique<TransliteBuild>();
        result->catalogSource = media_installation::driveRow(fileId);
        /* WIC is reached per-thread, and this is a worker. */
        const bool com =
            SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED));
        const std::wstring artwork =
            kikiDriveTempPath(fs::path(fileName).extension().wstring());
        std::wstring error;
        const auto cancelled = [cancel]() { return cancel->load(); };
        std::uint64_t lastBucket = static_cast<std::uint64_t>(-1);
        const auto report = [target, cancel, &lastBucket](std::uint64_t bytes) {
            if (cancel->load()) return false;
            const std::uint64_t bucket = bytes / (512 * 1024);
            if (bucket != lastBucket) {
                lastBucket = bucket;
                postResult(target, kDownloadProgress, static_cast<WPARAM>(-1),
                    std::make_unique<std::wstring>(std::to_wstring(bytes / 1024) + L" KB"));
            }
            return true;
        };
        BackglassDocument document;
        document.name = documentName;
        if (artwork.empty()) {
            result->error = L"Windows would not provide a temporary folder.";
        } else if (!fetchKikiDriveFile(fileId, artwork, kDriveArtworkByteLimit,
                                       &error, report)) {
            result->error = error;
        } else if (!transcodeToPng(artwork, 0, &document.backglassPng, &error, cancelled)) {
            result->error = error;
        } else {
            /* A missing preview is not worth failing the install over. */
            std::wstring ignored;
            transcodeToPng(artwork, kThumbnailEdge, &document.thumbnailPng,
                           &ignored, cancelled);
            document.projectGuid = newDocumentGuid();
            document.projectGuid2 = newDocumentGuid();
            document.assemblyGuid = newDocumentGuid();
            const std::string written = cancelled() ? std::string() : writeDirectB2s(document);
            const std::wstring path = kikiDriveTempPath(L".directb2s");
            result->documentPath = path;
            bool wrote = !written.empty() && !path.empty() && !cancelled();
            if (wrote) {
                std::ofstream out(fs::path(path), std::ios::binary);
                out.write(written.data(),
                          static_cast<std::streamsize>(written.size()));
                out.close();
                wrote = !out.fail();
            }
            if (!wrote)
                result->error = L"The backglass document could not be written.";
            else {
                result->documentPath = path;
                result->ok = true;
            }
        }
        removeKikiDriveTemp(artwork);
        if (com) CoUninitialize();
        if (cancelled()) { result->ok = false; result->error = L"Cancelled."; }
        // Cancellation must also finish the UI operation and dismiss its popup.
        postResult(target, kTransliteBuilt, 0, std::move(result));
    });
    CancelToken cancel = downloadCancel;
    progress.show(instance, window, L"Installing Kiki artwork",
                  context.launchpadPalette, [cancel, this]() {
                      cancel->store(true);
                      progress.disableCancel();
                  });
    progress.setIndeterminate(true);
    progress.setStatus(L"Fetching Kiki artwork", L"Contacting Google Drive...");
}

void State::transliteBuilt(std::unique_ptr<TransliteBuild> result) {
    const bool cancelled = downloadCancel && downloadCancel->load();
    downloading = false;
    downloadCancel.reset();
    progress.close();
    workers.reap();
    refreshActions();
    if (!result) return;
    if (cancelled) { setMessage(L"Cancelled."); return; }
    if (!result->ok) {
        setMessage(result->error.empty()
                       ? std::wstring(L"The translite could not be installed.")
                       : result->error);
        return;
    }
    /* installSource owns the overwrite prompt, the status line and removing
     * the temporary file, exactly as it does for a downloaded backglass. */
    installSource(result->documentPath, true, {{}, result->catalogSource});
}

}  // namespace kiki::native::backglass
