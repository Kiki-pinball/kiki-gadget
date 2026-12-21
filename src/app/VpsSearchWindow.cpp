#define NOMINMAX
#include "KikiGadgetOperations.h"
#include "modules/game_import/archive/rar/Rar.h"
#include "GameUpdates.h"
#include "platform/windows/FileRevision.h"
#include "vps/VpsBrowser.h"
#include "vps/VpsFeedbackDialog.h"
#include "modules/game_import/vps/VpxDownload.h"
#include "modules/launchpad/backglass/ForumSession.h"
#include "modules/launchpad/backglass/BackglassWindow.h"
#include "platform/windows/dialogs/ChoiceDialog.h"

namespace kiki::gadget_app {
namespace {
namespace vps = native::backglass;
namespace importer = native::vps_import;
namespace forum = native::forum;
struct VpsDialog final : vps_ui::VpsBrowser {
    AppState *app;
    std::wstring downloaded, serverName, staged, destination, installed;
    fs::path temporary;
    std::vector<std::string> members;
    forum::DownloadPage downloadChoices;
    forum::DownloadFlow flow;
    forum::Provider provider = forum::Provider::None;
    std::atomic<unsigned long long> received{0};
    unsigned long long shownBytes = 0;
    std::wstring phase;
    vps::BackglassOption sourceRelease;
    bool optedIn = false;
    explicit VpsDialog(AppState *state)
        : VpsBrowser(state->paths.configDirectory, state->workbench.launchpadPalette), app(state) {}
    ~VpsDialog() override {
        cancelled = true;
        if (worker.joinable()) worker.join();
        std::error_code ignored;
        if (!downloaded.empty()) fs::remove(downloaded, ignored);
        if (!staged.empty()) fs::remove(staged, ignored);
        if (!temporary.empty()) fs::remove(temporary, ignored);
    }
    bool prepare() {
        const auto *g = game(); if (!g || !release()) return false;
        sourceRelease = *release();
        optedIn = remind();
        std::wstring parent = app->setupSelections.selectedTablesDirectory;
        if (parent.empty()) parent = app->workbench.tablesRoot;
        if (parent.empty() || !native::directoryExists(parent)) {
            parent = choosePath(window, true, L"Choose the Tables directory for this VPX download", folderPicker(parent));
            if (parent.empty()) return false;
        }
        std::wstring name = importer::suggestedFolder(*g);
        native::text_entry::Options options;
        options.acceptLabel = L"Use this folder"; options.problemWith = importer::folderProblem;
        options.detail = L"The VPX will be placed inside a game folder under:\r\n" + parent;
        for (;;) {
            if (!native::text_entry::show(window, L"Name the table folder", L"Table (Manufacturer Year)",
                name, &name, dialogTheme(app), options)) return false;
            destination = (fs::path(parent) / name).wstring();
            if (!native::directoryExists(destination)) break;
            if (native::notice::show(window, (L"Use this existing folder?\r\n\r\n" + destination +
                L"\r\n\r\nAny existing VPX with the same filename will need separate replacement confirmation.").c_str(),
                L"Folder already exists", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) == IDYES) break;
        }
        std::error_code ec;
        if (temporary.empty()) {
            temporary = fs::path(app->paths.dataRoot) / L"cache" /
                (L"vps-import-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
            fs::create_directories(temporary.parent_path(), ec);
            if (ec || !fs::create_directory(temporary, ec)) { status(L"Could not create the download staging folder."); temporary.clear(); return false; }
        }
        downloaded = (temporary / L"download.bin").wstring(); staged = (temporary / L"table.vpx").wstring();
        DeleteFileW(downloaded.c_str()); DeleteFileW(staged.c_str());
        error.clear(); members.clear(); flow.visited.clear(); return true;
    }
    void fetch(const std::wstring &url) {
        received = 0; shownBytes = 0; phase = L"Downloading VPX"; status(phase + L"...");
        start([this, url] {
            forum::Session session(app->paths.dataRoot, provider); session.load();
            downloadChoices = {}; error.clear();
            ok = session.downloadFile(url, downloaded, &serverName,
                [this](std::uint64_t done, std::uint64_t) { received = done; return !cancelled; }, &error,
                &downloadChoices, [this](const std::wstring &line) { app->log.write(line); }, &flow);
        }, [this] {
            phase.clear(); actions();
            if (ok) { inspect(downloaded); return; }
            if (!error.empty()) { status(error); return; }
            std::vector<native::choice::Item> items;
            for (size_t i = 0; i < downloadChoices.choices.size(); ++i) {
                const auto &item = downloadChoices.choices[i]; items.push_back({static_cast<int>(i+1), item.name, item.detail});
            }
            if (items.empty()) { status(L"This page did not offer a downloadable file. Open the page to continue."); return; }
            const int chosen = native::choice::show(window, L"Choose the VPX download", L"Select a file from the download page",
                downloadChoices.message, items, 1, dialogTheme(app));
            if (chosen > 0 && static_cast<size_t>(chosen) <= items.size()) fetch(downloadChoices.choices[chosen-1].url);
        });
    }
    void inspect(const std::wstring &source) {
        const bool install = native::rar::needsTool(source);
        if (install && native::notice::show(window, native::rar::downloadQuestion,
                L"RAR support", MB_YESNO | MB_ICONQUESTION) != IDYES) {
            status(L"RAR download cancelled. Extract the VPX table manually to continue.");
            return;
        }
        status(install ? L"Downloading UnRAR from RARLAB..." : L"Inspecting the download for VPX tables...");
        start([this, source, install] {
            error.clear();
            ok = (!install || native::rar::installTool(&error)) &&
                importer::inspectDownload(source, serverName, &members, &error);
        }, [this, source] {
            actions(); if (!ok) { status(error); return; }
            size_t selected = 0;
            if (members.size() > 1) {
                std::vector<native::choice::Item> items;
                for (size_t i=0; i<members.size(); ++i) items.push_back({static_cast<int>(i+1), native::wide(members[i]), L"VPX table"});
                int chosen = native::choice::show(window, L"Choose the VPX table", L"This archive contains several tables",
                    L"Select the table to install. Companion files can be configured after adding it.", items, 1, dialogTheme(app));
                if (chosen <= 0 || static_cast<size_t>(chosen) > members.size()) return;
                selected = chosen - 1;
            }
            const auto member = members[selected];
            const auto target = fs::path(destination) / importer::memberFileName(member);
            bool overwrite = false;
            std::error_code targetError;
            const bool exists = fs::exists(target, targetError);
            if (targetError) { status(L"Could not inspect the destination: " + native::wide(targetError.message())); return; }
            if (exists) {
                overwrite = native::notice::show(window, (L"Replace this existing VPX file?\r\n\r\n" + target.wstring()).c_str(),
                    L"Confirm VPX replacement", MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
                if (!overwrite) return;
            }
            status(L"Extracting and checking the VPX table...");
            start([this, source, member, target, overwrite] {
                error.clear(); ok = importer::stageTable(source, member, staged, &error);
                if (!ok || cancelled) return;
                std::error_code ec; const bool created = fs::create_directory(destination, ec);
                if (ec) { ok = false; error = L"Could not create the table folder: " + native::wide(ec.message()); return; }
                // Stage beside the destination so the final rename is atomic even across drives.
                const auto sibling = target.wstring() + L".kiki-" + std::to_wstring(GetCurrentProcessId()) + L".tmp";
                ok = CopyFileW(staged.c_str(), sibling.c_str(), TRUE);
                if (ok) {
                    ok = !cancelled && MoveFileExW(sibling.c_str(), target.c_str(),
                        MOVEFILE_WRITE_THROUGH | (overwrite ? MOVEFILE_REPLACE_EXISTING : 0));
                    if (!ok) error = L"Could not install the VPX: " + native::windowsError(GetLastError());
                    DeleteFileW(sibling.c_str());
                } else error = L"Could not stage the VPX in the destination: " + native::windowsError(GetLastError());
                if (!ok && created) fs::remove(destination, ec);
                if (ok) installed = target.wstring();
            }, [this] { actions(); if (ok && !installed.empty()) {
                {
                    const auto *r = &sourceRelease;
                    std::string digest; native::update::sha256Bytes(native::utf8(installed), &digest);
                    const auto receipt = (fs::path(app->paths.configDirectory) / L"update-notifications.ini").wstring();
                    WritePrivateProfileStringW(L"vps-source", native::wide(digest).c_str(), r->pageUrl.c_str(), receipt.c_str());
                    WritePrivateProfileStringW(L"vps-version", native::wide(digest).c_str(), r->version.c_str(), receipt.c_str());
                    WritePrivateProfileStringW(L"vps-revision", native::wide(digest).c_str(), native::fileRevisionToken(installed).c_str(), receipt.c_str());
                    std::string fileHash;
                    if (native::update::sha256File(installed, &fileHash))
                        WritePrivateProfileStringW(L"vps-installed", native::wide(digest).c_str(), native::wide(fileHash).c_str(), receipt.c_str());
                    const auto offers=app->availableUpdates;
                    for (const auto &offer : offers) {
                        const auto split=offer.revision.find(L'|');
                        if (offer.kind==native::update_availability::Kind::Spreadsheet &&
                            native::update_availability::forGame(offer,destination) &&
                            offer.url==r->pageUrl && offer.revision.substr(0,split)==r->version)
                            completeAvailableUpdate(app,offer.kind,offer.identity,offer.revision);
                    }
                }
                DestroyWindow(window);
            } else status(error); });
        });
    }
    void idle() override {
        VpsBrowser::idle();
        if (!busy || phase.empty()) return;
        const auto bytes = received.load(); if (bytes == shownBytes) return;
        shownBytes = bytes; status(phase + L": " + std::to_wstring(bytes / (1024*1024)) + L" MB");
    }
    void accounts() {
        EnableWindow(window, FALSE);
        showDownloadAccountsWindow(app);
        EnableWindow(window, TRUE);
        SetForegroundWindow(window);
    }
    void command(int id, int notification) override {
        if ((id == Install || id == LocalFile) && searchAt) {
            search();
            status(L"Check the selected release, then choose Download or Install.");
            return;
        }
        if (id == Accounts) { accounts(); return; }
        if (id == Install && release() && forum::providerForUrl(release()->pageUrl) == forum::Provider::None)
            id = LocalFile;
        if (id == Install) {
            const auto *r = release(); if (!r) return;
            const auto url = r->pageUrl; provider = forum::providerForUrl(url);
            if (provider == forum::Provider::None) return;
            forum::Session session(app->paths.dataRoot, provider); session.load();
            if (!session.signedIn()) {
                accounts(); session.load();
                if (!session.signedIn()) { status(L"Sign in to " + std::wstring(forum::providerName(provider)) + L" using Download accounts, then try again."); return; }
            }
            if (prepare()) fetch(url);
        } else if (id == LocalFile) {
            if (!current || !release()) return;
            const auto source = choosePath(window, false, L"Choose a VPX table or ZIP, RAR, or 7z download",
                {importDownloadsFolder(app), L"VPX tables and archives", L"*.vpx;*.zip;*.rar;*.7z"});
            if (source.empty()) return;
            const auto prompt = L"Is this the file from the selected VPS release?\r\n\r\n" +
                fs::path(source).filename().wstring() + L"\r\n" + current->title + L"  ·  " +
                current->description() + L"\r\n" + current->credit() +
                L"\r\n\r\nGadget will keep this release’s credits and feedback link.";
            if (native::notice::show(window, prompt.c_str(), L"Confirm VPS release",
                    MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES || !prepare()) return;
            serverName = fs::path(source).filename().wstring(); inspect(source);
        } else VpsBrowser::command(id, notification);
    }
};
}
void beginVpsSearch(AppState *state) {
    searchGameTables(state, {});
}
void searchGameTables(AppState *state, const std::wstring &query) {
    if (!state) return;
    // Finish an already-running refresh before a second session writer starts.
    if (state->forumRefreshWorker.joinable()) state->forumRefreshWorker.join();
    struct Pause { HWND window = nullptr; ~Pause() { if (window && IsWindow(window)) EnableWindow(window, TRUE); } } paused;
    if (!native::backglass::pauseBackglassForAccountManagement(&paused.window)) {
        native::notice::show(state->window, L"Wait for the current media download or sign-in to finish.", L"Download account is in use", MB_OK); return;
    }
    VpsDialog dialog(state); dialog.initialQuery = query;
    dialog.open(state->window);
    if (dialog.installed.empty()) return;
    const auto release = native::vps_feedback::describe(native::vps_feedback::Kind::Table, dialog.sourceRelease);
    if (!native::vps_feedback::downloaded(state->paths.configDirectory, release,
            dialog.installed, dialog.installed, dialog.optedIn))
        appendStatus(state, L"The VPX was installed but its feedback reminder couldn’t be saved.");
    const auto directory = fs::path(dialog.installed).parent_path().wstring();
    registerTableDirectory(state, directory);
    const auto tablePath = dialog.installed;
    refreshSimpleTables(state, [state, directory, tablePath] {
        if (!selectTableDirectory(state, directory)) return;
        if (const auto *table = selectedSimpleTable(state)) {
            if (!selectGameTableFile(state, *table, tablePath, true)) return;
            refreshSimpleSelection(state);
        }
    });
    appendStatus(state, L"Downloaded VPX and added " + directory + L". Use the game's setup actions to configure its ROM, backglass, and other companions.");
    if (!dialog.closing)
        vps_ui::FeedbackDialog(state->paths.configDirectory, state->workbench.launchpadPalette, &release, true).open(state->window);
}
} // namespace kiki::gadget_app
