#include "RadiumViewerCommands.h"
#include "KikiGadgetOperations.h"
#include "modules/download_accounts/GoogleDriveFiles.h"
#include "platform/windows/dialogs/OwnedDialog.h"
#include "../modules/diagnostics/radium_viewer/RadiumViewerLaunch.h"
#include "../modules/game_library/paths/NearbyFolder.h"
#include "../platform/windows/ApplicationLaunch.h"

namespace kiki::gadget_app {

namespace {
struct RadiumDownload {
    native::progress_popup::Window popup;
    std::thread worker;
    std::atomic_bool cancel{false};
    std::atomic<std::uint64_t> received{0};
    bool ok = false;
    unsigned shown = 101;
    std::wstring error;
    static constexpr UINT finished = WM_APP + 0x375;
    static constexpr UINT_PTR timer = 375;
    static LRESULT CALLBACK messages(HWND window, UINT message, WPARAM w, LPARAM l,
                                     UINT_PTR id, DWORD_PTR data) {
        auto *download = reinterpret_cast<RadiumDownload *>(data);
        if (message == finished) {
            if (download->worker.joinable()) download->worker.join();
            download->popup.close();
            return 0;
        }
        if (message == WM_TIMER && w == timer && !download->cancel) {
            const unsigned percent = static_cast<unsigned>(download->received.load() * 100 / native::radium_viewer::installerBytes);
            if (download->shown != percent) { download->shown = percent; download->popup.setPercent(percent); }
            return 0;
        }
        if (message == WM_NCDESTROY) { KillTimer(window,timer); RemoveWindowSubclass(window,messages,id); }
        return DefSubclassProc(window,message,w,l);
    }
};
void downloadRadium(AppState *state) {
    namespace viewer = native::radium_viewer;
    if (!state->sharedAccess) return;
    const auto directory = fs::path(state->paths.cacheDirectory) / L"radium-editor";
    const auto installer = directory / L"Kiki-Radium-Editor-Setup.exe";
    std::error_code ec; fs::create_directories(directory,ec);
    if (ec) { native::notice::show(state->window,L"Could not create the Radium download folder.",L"Download unavailable",MB_OK|MB_ICONERROR); return; }
    std::string existingHash;
    if (!native::update::sha256File(installer.wstring(),&existingHash) || existingHash != viewer::installerSha256) {
        fs::remove(installer,ec);
        RadiumDownload download;
        if (!download.popup.show(GetModuleHandleW(nullptr),state->window,L"Download Radium Editor",
                state->workbench.launchpadPalette,[&] {
                    download.cancel=true; download.popup.disableCancel();
                    download.popup.setStatus(L"Cancelling download",L"Waiting for the current transfer to stop safely...");
                })) return;
        const HWND popup=download.popup.handle();
        if (!SetWindowSubclass(popup,RadiumDownload::messages,1,reinterpret_cast<DWORD_PTR>(&download)) ||
            !SetTimer(popup,RadiumDownload::timer,100,nullptr)) {
            download.popup.close();
            appendStatus(state,L"Could not open the Radium download progress view.");
            return;
        }
        download.popup.setStatus(L"Downloading Radium Editor",L"Downloading and verifying the Windows installer from Kiki's Google Drive.");
        download.popup.setPercent(0);
        download.worker=std::thread([&] {
            try {
                download.ok=native::google_drive::downloadVerifiedGoogleFile(viewer::installerFileId,installer.wstring(),
                    viewer::installerBytes,viewer::installerSha256,&download.error,[&](std::uint64_t bytes) {
                        download.received=bytes; return !download.cancel.load();
                    });
            } catch (...) { download.error=L"The Radium download could not finish. Please try again."; }
            PostMessageW(popup,RadiumDownload::finished,0,0);
        });
        native::owned_dialog::runLoop(state->window,popup,nullptr);
        bool cancelled = download.cancel.load();
        if (download.worker.joinable()) {
            cancelled = true; download.cancel=true; download.worker.join();
        }
        if (cancelled) { download.popup.close(); return; }
        if (!download.ok) {
            native::notice::show(state->window,download.error.c_str(),L"Radium download unavailable",MB_OK|MB_ICONERROR);
            return;
        }
    }
    const auto opened=ShellExecuteW(state->window,L"open",installer.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(opened)<=32)
        native::notice::show(state->window,L"The verified installer was downloaded but Windows could not open it.",L"Radium installer",MB_OK|MB_ICONERROR);
}
} // namespace

void openSelectedGameRadiumScenes(AppState *state) {
    if (!state) return;
    const auto *table = selectedSimpleTable(state);
    if (!table) return;
    const auto gameRoot = selectedRomRoot(state, *table);
    if (gameRoot.empty() || !kiki::native::directoryExists(gameRoot)) {
        kiki::native::notice::show(state->window,
            L"Choose an existing extracted ROM folder for this game first.",
            L"Radium scenes unavailable", MB_OK | MB_ICONINFORMATION);
        return;
    }

    namespace viewer = kiki::native::radium_viewer;
    std::wstring directory = state->workbench.radiumViewerDirectory.empty()
        ? viewer::defaultDirectory() : state->workbench.radiumViewerDirectory;
    std::wstring error;
    if (!viewer::validateDirectory(directory, &error)) {
        int action = 2;
        if (state->sharedAccess && viewer::installerFileId[0]) {
            action = native::choice::show(state->window,L"Radium Editor",
                L"Open this game's Radium scenes",
                L"Radium is a separate scene viewer and editor. Download the Windows installer, or choose a copy you already have.",
                {{1,L"Download Radium Editor",L"Download the verified installer using your Gadget Google sign-in, then open setup."},
                 {2,L"Choose an existing copy",L"Select the folder where Radium is installed"},
                 {3,L"Not now",L"Return to your library"}},1,dialogTheme(state));
        }
        if (action==1) { downloadRadium(state); return; }
        if (action!=2) return;
        directory = choosePath(state->window, true,
            L"Choose the Radium Editor installation folder",
            folderPicker(kiki::native::nearby::folder({directory})));
        if (directory.empty()) return;
    }
    viewer::LaunchPlan plan;
    if (!viewer::prepareLaunch(directory, gameRoot, &plan, &error)) {
        kiki::native::notice::show(state->window, error.c_str(),
            L"Radium Viewer unavailable", MB_OK | MB_ICONERROR);
        return;
    }
    if (directory != state->workbench.radiumViewerDirectory) {
        const auto previous = state->workbench.radiumViewerDirectory;
        state->workbench.radiumViewerDirectory = directory;
        if (!kiki::native::workbench::saveSettings(
                state->paths, state->workbench, &error)) {
            state->workbench.radiumViewerDirectory = previous;
            kiki::native::notice::show(state->window, error.c_str(),
                L"Radium Viewer setting was not saved", MB_OK | MB_ICONERROR);
            return;
        }
    }
    if (!kiki::native::application_launch::launch(plan.executable, plan.arguments, &error))
        kiki::native::notice::show(state->window, error.c_str(),
            L"Radium Viewer did not open", MB_OK | MB_ICONERROR);
}

}  // namespace kiki::gadget_app
