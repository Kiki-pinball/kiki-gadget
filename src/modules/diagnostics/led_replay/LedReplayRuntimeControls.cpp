#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "LedReplayWindowDetail.h"
#include "core/SignedUpdateContract.h"
#include "modules/workspace/presentation/WorkspaceWindowTitle.h"
#include <algorithm>
#include <commdlg.h>
#include <filesystem>
#include <fstream>

namespace kiki::native::led_replay_window {
namespace fs = std::filesystem;

int Window::Impl::lampLevel(bool current, std::size_t index) const {
    if (runtimeRendering) {
        const auto *sample = runtimeTimelines[current ? 1 : 0].at(playback.offset(), playback.cursor());
        return sample && index < sample->values.size() ? sample->values[index] : 0;
    }
    const auto &lamp = lampInventory[index];
    return playback.displayLevel(current, lamp.slot, lamp.index, modeled);
}

void Window::Impl::runtimeLabels() {
    const auto name = [&](unsigned i, const std::wstring &path) {
        const auto &hash = runtimeTimelines[i].sha256;
        return fs::path(path).filename().wstring() + (hash.empty() ? L"" : L" [" + wide(hash.substr(0, 12)) + L"]");
    };
    const auto caption = workspace_title::taskbarTitle(workspace_title::Role::LedReplay, replayGame.title);
    SetWindowTextW(window, caption.c_str());
    const auto text = L"Game: " + (replayGame.profile.empty() ? L"reading log..." : replayGame.profile) +
        (replayGame.profile.empty() ? L"" : replayGame.fromLog ? L" (from log)" : L" (selected game fallback)") +
        L"   |   Current: " + name(0, runtimeA) + L"   |   Previous: " + name(1, runtimeB);
    SetWindowTextW(GetDlgItem(window, detail::IdRuntimeNames), text.c_str());
}

void Window::Impl::loadRuntimePreferences() {
    if (!paths) return;
    std::ifstream file(fs::path(paths->configDirectory) / L"led-replay-runtimes.txt", std::ios::binary);
    std::string a, b;
    if (std::getline(file, a) && std::getline(file, b)) {runtimeA = wide(a); runtimeB = wide(b);}
}

void Window::Impl::saveRuntimePreferences() {
    if (!paths) return;
    std::error_code error;
    fs::create_directories(paths->configDirectory, error);
    std::ofstream file(fs::path(paths->configDirectory) / L"led-replay-runtimes.txt", std::ios::binary);
    file << utf8(runtimeA) << '\n' << utf8(runtimeB) << '\n';
    file.close();
    if (!file) setStatus(L"Runtime choices work for this session, but their preferences could not be saved.");
}

void Window::Impl::chooseRuntime(bool candidate) {
    if (loading.valid()) return;
    pause();
    std::array<wchar_t, 32768> selected{};
    // The picker opens on the file the slot uses now, so a tester sees
    // which runtime they are replacing and where it lives.
    const std::wstring &current = candidate ? runtimeB : runtimeA;
    std::wstring folder;
    if (!current.empty() && current.size() < selected.size()) {
        std::copy(current.begin(), current.end(), selected.begin());
        folder = fs::path(current).parent_path().wstring();
    }
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog); dialog.hwndOwner = dialogOwner ? dialogOwner : window;
    dialog.lpstrFile = selected.data(); dialog.nMaxFile = static_cast<DWORD>(selected.size());
    dialog.lpstrInitialDir = folder.empty() ? nullptr : folder.c_str();
    dialog.lpstrTitle = candidate ? L"Select the previous runtime DLL" : L"Select the current runtime DLL";
    dialog.lpstrFilter = L"Kiki runtime DLL (*.dll)\0*.dll\0\0";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog)) return;
    (candidate ? runtimeB : runtimeA) = selected.data();
    runtimeLabels();
    if (!logPath.empty()) analyze();
    saveRuntimePreferences();
}

std::wstring Window::Impl::runtimeReport() const {
    std::wstring text = L"RUNTIME PLAYBACK\r\nGame: " + replayGame.profile +
        (replayGame.fromLog ? L" (identified by the recording)\r\n" : L" (log has no game identifier; using the selected game)\r\n") +
        L"Playfield assets: " + (replayGame.gamePath.empty() ? replayGame.tableDirectory : replayGame.gamePath) + L"\r\n" + runtimeInputDescription + L"\r\n";
    for (unsigned i = 0; i < 2; ++i) {
        const auto &timeline = runtimeTimelines[i];
        text += std::wstring(i ? L"Previous: " : L"Current: ") + (i ? runtimeB : runtimeA) +
            L"\r\nSHA-256: " + wide(timeline.sha256) + L"\r\n";
        if (!timeline.error.empty()) text += L"Unavailable: " + timeline.error + L"\r\n";
        for (const auto &lamp : timeline.unsupportedLamps) text += L"No runtime output: " + lamp + L"\r\n";
        if (timeline.tailLimited) text += L"Tail limited to 10 seconds after the recording; outputs may still be changing.\r\n";
    }
    text += L"Different output intervals: " + std::to_wstring(runtimeDifferences.size()) +
        L". Compares lamps available in both builds. Next difference jumps to the next interval. Samples: 20 ms and after every input command.\r\n";
    if (!runtimeTimelines[0].sha256.empty() && runtimeTimelines[0].sha256 == runtimeTimelines[1].sha256)
        text += L"The runtime DLLs are identical. Select a different build with Previous runtime to compare them.\r\n";
    return text + L"\r\nPROTOCOL INSPECTOR (independent of runtime A/B output)\r\n";
}
}
