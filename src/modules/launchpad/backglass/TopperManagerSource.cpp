#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "TopperSource.h"

#include "BackglassWindowDetail.h"
#include "TopperInstall.h"
#include "TopperManagerDialog.h"
#include "platform/windows/dialogs/Notice.h"

#include <filesystem>
#include <fstream>

/* The topper window's side of per-game topper management: recognising a
 * row this table already downloaded before any network is touched, and
 * the "Manage toppers" dialog over the files beside the table. */
namespace kiki::native::backglass {

namespace {
namespace fs = std::filesystem;
}  // namespace

bool reuseDownloadedTopper(State &state, const BackglassOption &option,
                           const std::wstring &selectedUrl) {
    const std::wstring url =
        selectedUrl.empty() ? option.pageUrl : selectedUrl;
    std::wstring installed;
    const auto identity = media_installation::stableSource(url, true);
    // If a provider offers no durable asset ID, do not confuse two files in
    // the same pack after stripping their temporary query parameters.
    if (!selectedUrl.empty() && selectedUrl.find(L'?') != std::wstring::npos &&
        identity == media_installation::stableSource(url)) return false;
    if (identity.empty() || topperVideoSource(state.context.tablePath) != identity ||
        !topperInstalled(state.context.tablePath, &installed))
        return false;
    // Older pack installs recorded only the asset URL. Once the chooser proves
    // the match, retain its parent row so the main list can identify it too.
    std::wstring error;
    if (!topper_media::recordSource(state.context.tablePath, topper_media::Kind::Video,
                                    {url, option.pageUrl}, &error)) {
        state.setMessage(error);
        return true;
    }
    /* This very download already sits beside the table; just make sure it
     * is what the next launch shows. */
    if (state.context.onSwitchToDownloads)
        state.context.onSwitchToDownloads(false);
    state.saveFeedback(installed, option.pageUrl);
    state.refreshInstalledStatus();
    state.setMessage(L"Already downloaded for this table — the topper "
                     L"shows " + fs::path(installed).filename().wstring() +
                     L".");
    return true;
}

/* A finished download has a staging name and possibly a misleading server
 * filename; the content signature decides the image or video extension.
 * Unsupported downloads are refused before installation. Only durable source
 * identifiers are saved in Gadget's media catalog after installation. */
void finishTopperDownload(State &state, const std::wstring &downloadedPath,
                          const std::wstring &serverFileName,
                          const std::wstring &sourceUrl,
                          const std::wstring &catalogSource) {
    std::ifstream input(fs::path(downloadedPath), std::ios::binary);
    std::string leading(4096, '\0');
    input.read(leading.data(), static_cast<std::streamsize>(leading.size()));
    leading.resize(static_cast<std::size_t>(input.gcount()));
    input.close();
    std::wstring error;
    const std::wstring extension =
        topperDownloadExtension(leading, serverFileName, &error);
    if (extension.empty()) {
        DeleteFileW(downloadedPath.c_str());
        state.setMessage(error);
        notice::show(state.window, error.c_str(),
                     downloadFailedTitle(state.context.kind),
                     MB_OK | MB_ICONWARNING);
        return;
    }
    const std::wstring typed = downloadedPath + L"." + extension;
    DeleteFileW(typed.c_str());
    const bool renamed = MoveFileExW(downloadedPath.c_str(), typed.c_str(),
                                     MOVEFILE_REPLACE_EXISTING);
    if (!renamed) {
        DeleteFileW(downloadedPath.c_str());
        state.setMessage(L"Could not prepare the downloaded topper file.");
        return;
    }
    installTopperSourceFile(state, typed, true,
                            sourceUrl, catalogSource);
}

void openTopperManager(State &state) {
    if (state.downloading || state.signingIn) return;
    topper_manager::DialogContext context;
    context.tablePath = state.context.tablePath;
    context.gameLabel = state.context.gameDisplayName;
    context.palette = state.context.launchpadPalette;
    context.kikiBuiltIn = state.context.kikiLedTopper;
    context.kikiBlocked = state.context.kikiPromptBlocked;
    context.activeKind = state.context.activeTopperKind
        ? state.context.activeTopperKind() : std::wstring();
    const topper_manager::DialogResult result =
        topper_manager::show(state.window, state.instance, context);
    using Action = topper_manager::DialogResult::Action;
    switch (result.action) {
        case Action::UseVideo:
            /* Releases a Kiki or off choice so the installed download is
             * what the next launch shows. */
            if (state.context.onSwitchToDownloads)
                state.context.onSwitchToDownloads(false);
            state.setMessage(L"Topper shows the installed download.");
            break;
        case Action::UseImage:
            if (state.context.onSwitchToDownloads)
                state.context.onSwitchToDownloads(true);
            state.setMessage(L"Topper shows the installed image.");
            break;
        case Action::UseKiki:
            if (state.context.onKikiTopperActivated)
                state.context.onKikiTopperActivated();
            state.setMessage(L"Kiki topper selected. Any required artwork must finish downloading before it can show.");
            break;
        case Action::InstallFile:
            state.confirmBrowserSource();
            installTopperSourceFile(state, result.path, false, {},
                                    state.feedbackSource ? state.feedbackSource->pageUrl : L"");
            break;
        case Action::None:
            break;
    }
    /* Deletions happen inside the dialog; the status line and toggle must
     * see them either way. */
    state.refreshInstalledStatus();
    state.refreshActions();
}

}  // namespace kiki::native::backglass
