#include "WorkspaceWindowOperations.h"

namespace kiki::native::workspace {

bool handlePlaytestCommand(Context *context, int id, WPARAM wParam) {
    HWND window = context->window;
    if (context->kind != Kind::Playtests) return false;
        if (id == IdPlaytestScope && HIWORD(wParam) == CBN_SELCHANGE) {
            context->playtestAllGames = SendMessageW(
                GetDlgItem(window, IdPlaytestScope), CB_GETCURSEL, 0, 0) == 1;
            reloadPlaytests(context);
            return true;
        }
        if (id == IdPlaytestSwitches || id == IdPlaytestDevices) {
            context->owner->show(id == IdPlaytestSwitches
                ? Kind::Switches : Kind::Devices);
            return true;
        }
        if (id == IdPlaytestScenario &&
            HIWORD(wParam) == CBN_SELCHANGE) {
            populatePlaytestActions(context);
            selectIdlePlaytestGame(context);
            return true;
        }
        if (id == IdPlaytestAction &&
            HIWORD(wParam) == CBN_SELCHANGE) {
            updatePlaytestDetails(context);
            return true;
        }
        if (id == IdPlaytestRun) {
            beginPlaytest(context, false);
            return true;
        }
        if (id == IdPlaytestRestartRun) {
            beginPlaytest(context, true);
            return true;
        }
        if (id == IdPlaytestStop) {
            stopPlaytest(context, L"Stopped by the user.");
            return true;
        }
        if (id == IdCheckpointSave) {
            saveCheckpoint(context);
            return true;
        }
        if (id == IdCheckpointRestore) {
            restoreCheckpoint(context);
            return true;
        }
        if (id == IdCheckpointDrop) {
            dropCheckpoint(context);
            return true;
        }
        if (id == IdPlaytestReload) {
            reloadPlaytests(context);
            return true;
        }
        if (id == IdPlaytestNew) {
            std::wstring path;
            std::wstring error;
            if (!playtest::createTemplate(
                    context->owner->tableDirectory,
                    playtestProfile(context),
                    &path, &error)) {
                kiki::native::notice::show(window, error.c_str(),
                            L"Playtest template was not created",
                            MB_OK | MB_ICONERROR);
            } else {
                reloadPlaytests(context);
                ShellExecuteW(window, L"open", path.c_str(), nullptr,
                              nullptr, SW_SHOWNORMAL);
            }
            return true;
        }
        if (id == IdPlaytestFolder) {
            const std::wstring folder = playtest::directory(
                context->owner->tableDirectory);
            if (!directoryExists(folder)) {
                std::wstring path;
                std::wstring error;
                if (!playtest::createTemplate(
                        context->owner->tableDirectory,
                        playtestProfile(context),
                        &path, &error)) {
                    kiki::native::notice::show(window, error.c_str(),
                                L"Playtests folder is unavailable",
                                MB_OK | MB_ICONERROR);
                    return true;
                }
                reloadPlaytests(context);
            }
            ShellExecuteW(window, L"open", folder.c_str(), nullptr,
                          nullptr, SW_SHOWNORMAL);
            return true;
        }
    return false;
}

}  // namespace kiki::native::workspace
