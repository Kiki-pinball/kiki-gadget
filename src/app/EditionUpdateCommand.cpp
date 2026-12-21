#include "KikiGadgetOperations.h"
#include "EditionUpdate.h"
#include "../platform/windows/DataManagement.h"
#include "modules/game_import/package/Package.h"

namespace kiki::gadget_app {

int runEditionUpdateCommand(AppState *state, bool apply) {
    if (!edition_update::available()) {
        writeConsole(L"This edition has no update source of its own. Nothing was checked or changed.\r\n", true);
        return 3;
    }
    const edition_update::Setup setup{state->paths.dataRoot, state->paths.executable, findVpxExecutable(state), {},
        [state](const std::wstring &text) { state->log.write(L"[edition-update] " + text); }};
    const std::atomic<bool> cancel{false};
    const auto offer = edition_update::check(setup, cancel);
    const auto installed = native::wide(native::pipeline::installedVersion());
    state->log.write(L"[edition-update] installed=" + installed + L" offered=" + native::wide(offer.version) +
                     L" status=" + offer.status);
    if (!offer.checked) {
        writeConsole(offer.detail + L"\r\n", true);
        return 3;
    }
    if (!offer.newer()) {
        writeConsole(L"Installed " + installed + L". " + offer.detail + L"\r\n");
        return 0;
    }
    writeConsole(L"Installed " + installed + L". " + (offer.unfinished ? offer.detail
        : L"Offered " + native::wide(offer.version) + L" (" + std::to_wstring(offer.bytes) + L" bytes).") + L"\r\n");
    if (!apply) return 0;
    if (native::data_management::vpxRunning()) {
        writeConsole(L"Close Visual Pinball first. Nothing was changed.\r\n", true);
        return 4;
    }
    native::pipeline::GadgetUpdate gadget;
    std::wstring phase;
    const auto applied = edition_update::apply(setup, offer, gadget, updateId(), cancel,
        [&](const native::update_progress::Activity &activity) {
            if (activity.phase == phase) return;
            phase = activity.phase;
            writeConsole(phase + L"\r\n");
        });
    state->log.write(L"[edition-update] ok=" + std::to_wstring(applied.ok) + L" restart=" +
                     std::to_wstring(applied.restart) + L" " + applied.message);
    if (!applied.message.empty()) writeConsole(applied.message + L"\r\n", !applied.ok);
    if (applied.restart)
        writeConsole(L"The update to Gadget " + native::wide(offer.version) +
                     L" is prepared. Start Gadget and choose Check for Updates, then Update Now, to restart into it.\r\n");
    else if (applied.ok && applied.message.empty())
        writeConsole(L"The update is complete.\r\n");
    return applied.ok ? 0 : 5;
}

int runEditionSupportCommand(AppState *state, bool install) {
    if (!edition_update::available()) {
        writeConsole(L"This edition has no support source of its own. Nothing was checked or changed.\r\n", true);
        return 3;
    }
    const std::wstring vpx = findVpxExecutable(state);
    if (vpx.empty()) {
        writeConsole(L"No Visual Pinball 10.9 is selected in this data folder ([setup] vpx_executable in "
                     L"config\\kiki.ini). Nothing was changed.\r\n", true);
        return 4;
    }
    const edition_update::Setup setup{state->paths.dataRoot, state->paths.executable, vpx, {},
        [state](const std::wstring &text) { state->log.write(L"[edition-support] " + text); }};
    const auto source = edition_update::supportSource(setup);
    writeConsole(L"Visual Pinball: " + vpx + L"\r\n");
    if (!source.problem.empty()) {
        writeConsole(source.problem + L"\r\n", true);
        return 4;
    }
    writeConsole(L"Source: " + (source.folder.empty() ? std::wstring(L"the Shared Library")
                                                     : source.folder + L" (or the Shared Library if it does not match)") +
                 L"\r\n");
    const std::atomic<bool> cancel{false};
    const auto checked = edition_update::checkSupport(setup, cancel);
    if (!checked.ok) {
        state->log.write(L"[edition-support] " + checked.error);
        writeConsole(checked.error + L"\r\n", true);
        if (checked.offerUpdate) writeConsole(L"Check for a Gadget update: --check-edition-update\r\n", true);
        return 5;
    }
    writeConsole(L"The support can be installed.\r\n");
    if (!install) return 0;
    std::wstring phase;
    const auto installed = edition_update::installSupport(setup, false, cancel,
        [&](const native::update_progress::Activity &activity) {
            if (activity.phase == phase) return;
            phase = activity.phase;
            writeConsole(phase + L"\r\n");
        });
    state->log.write(L"[edition-support] ok=" + std::to_wstring(installed.ok) + L" " +
                     (installed.ok ? installed.message : installed.error));
    if (!installed.ok) {
        writeConsole(installed.error + L"\r\n", true);
        if (installed.offerUpdate) writeConsole(L"Check for a Gadget update: --check-edition-update\r\n", true);
        return 5;
    }
    writeConsole(installed.message + L"\r\n");
    writeConsole(L"Files changed: " + std::to_wstring(installed.changedFiles.size()) + L"\r\n");
    for (const auto &path : installed.deferredCleanup) {
        // Files still in use go at the next setup run, as in the window.
        native::package::FileDigests digest;
        if (native::package::hashFile(path, &digest, nullptr))
            WritePrivateProfileStringW(L"plugin-cleanup", path.c_str(), native::wide(digest.sha256).c_str(),
                                       state->paths.configFile.c_str());
        writeConsole(L"Warning: still in use, removed later: " + path + L"\r\n");
    }
    return 0;
}

}  // namespace kiki::gadget_app
