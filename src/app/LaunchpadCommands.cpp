#include "LaunchpadStyle.h"
#include "modules/launchpad/notes/InsiderNotice.h"
#include "platform/windows/dialogs/OptionalNotice.h"
#include "platform/windows/PopupMenu.h"
#include "UpdatePreviewWindow.h"
#include "EditionUpdate.h"
#include "modules/updates/sources/PipelineUpdate.h"
#include "modules/workspace/shell/ToolWindowChrome.h"

namespace kiki::gadget_app {

void showUpdateTools(AppState *state) {
    HWND window=state->window;
    UpdateChoice choice = UpdateChoice::Gadget;
    if (chooseUpdateChoice(window, &choice) && !state->closeDeadline) {
        if (choice == UpdateChoice::ReleaseNotes) {
            showReleaseNotes(state, true);
        } else if (choice == UpdateChoice::Gadget) {
            if (state->updateUiState == UpdateUiState::Available) {
                offerUpdateNow(state);
            } else if (native::pipeline::usePipelineUpdates(state->workbench.updateFeed)) {
                showUpdateChecklist(state);
            } else if (state->workbench.updateFeed.empty()) {
                kiki::native::notice::show(
                    window,
                    L"This build does not contain a signed kiki-gadget update source. Kiki left everything unchanged.",
                    L"Gadget updates are not configured",
                    MB_OK | MB_ICONINFORMATION);
            } else {
                beginUpdateWork(state, false,
                                UpdateScope::Frontend);
            }
        } else if (choice == UpdateChoice::VisualPinball) {
            updateVisualPinball(state);
        } else {
            updateLatestVpxPackage(state);
        }
    }
}

void handleLaunchpadCommand(AppState *state, int id) {
    HWND window = state->window;
    if (id == IdSimpleDisplayScaling || id == IdSimpleDisplayOrientation) {
        const size_t action = id == IdSimpleDisplayScaling ? 6 : 7;
        if (state->workbench.inputBindings[action].display.monitorPath.empty())
            configureDisplayBinding(state, action);
        else runDisplayBinding(state, action);
    } else if (id == IdSimpleUpdate) {
        if (GetKeyState(VK_SHIFT) & 0x8000) {
            showUpdateTools(state);
            return;
        }
        // An edition's own update that waits only for its restart is finished
        // here; any other unfinished step goes through the checklist.
        if (edition_update::available()) {
            if (!state->preparedUpdateHelper.empty() && edition_update::restartAllowed(
                    {state->paths.dataRoot, state->paths.executable, findVpxExecutable(state), {}, {}}))
                offerUpdateNow(state);
            else showUpdateChecklist(state);
            return;
        }
        showUpdateChecklist(state);
    } else if (id == IdSimplePaletteToggle) {
        RECT button{};
        if (!GetWindowRect(GetDlgItem(window, id), &button)) return;
        HMENU menu = CreatePopupMenu();
        if (!menu) return;
        const auto current = launchpadPalette(state);
        for (int choice : kPaletteChoiceIds) {
            const auto palette = native::tool_theme::launchpadForPalette(paletteNameForControl(choice));
            const bool checked = std::wstring_view(current.label) == palette.label;
            AppendMenuW(menu, MF_STRING | (checked ? MF_CHECKED : MF_UNCHECKED), choice, palette.label);
        }
        const auto swatch = [](UINT command) {
            return native::tool_theme::forPalette(paletteNameForControl(command)).accent;
        };
        const UINT chosen = native::PopupMenu(window, menu,
            native::tool_theme::forPalette(state->workbench.launchpadPalette), nullptr, swatch)
            .choose({button.left, button.bottom + dpiPixels(state->dpi, 4)});
        if (chosen && IsWindow(window)) handleLaunchpadCommand(state, chosen);
    } else if (id == IdSimpleGamesTab || id == IdSimpleIcTab) {
        const auto targetPage = id == IdSimpleIcTab ? LaunchpadPage::Insider : LaunchpadPage::Games;
        namespace notes = native::notifications;
        auto &preferences = state->workbench.notifications;
        if (targetPage == LaunchpadPage::Insider && !preferences.isHidden(notes::insiderKey)) {
            const auto choice = native::notice::showOptional(window, notes::insiderMessage,
                notes::insiderTitle, notes::hideLabel);
            if (!IsWindow(window)) return;
            if (choice == native::notice::OptionalChoice::Checked) {
                preferences.hide(notes::insiderKey);
                std::wstring error;
                if (!native::workbench::saveSettings(state->paths, state->workbench, &error)) {
                    preferences.hide(notes::insiderKey, false);
                    native::notice::show(window, error.c_str(), L"Could not save the preference", MB_OK | MB_ICONWARNING);
                    if (!IsWindow(window)) return;
                }
            }
        }
        if (state->launchpadPage == targetPage) return;
        const auto started = state->settings.debugLogs ? GetTickCount64() : 0;
        if (id != IdSimpleGamesTab) ensureLibraryViewsInitialized(state);
        state->launchpadPage = targetPage;
        showLaunchpad(state);
        if (started) {
            const wchar_t *pageName = targetPage == LaunchpadPage::Games ? L"Games" : L"Insider Connected";
            state->log.write(std::wstring(L"[ui] tab=") + pageName +
                L" dispatch_ms=" + std::to_wstring(GetTickCount64() - started));
        }
    } else if (paletteNameForControl(id)) {
        state->workbench.launchpadPalette = paletteNameForControl(id);
        native::tool_chrome::rememberTheme(window,native::tool_theme::forPalette(state->workbench.launchpadPalette));
        kiki::native::workbench::saveSettings(
            state->paths, state->workbench, nullptr);
        SetWindowTextW(GetDlgItem(window, IdSimplePaletteToggle),
                       launchpadPalette(state).label);
        applyWindowChrome(state);
        applyLibraryPalette(state);
        releaseRenderTarget(state);
        redrawWindowAndChildren(window);
    } else if (id == IdSimpleWindowMinimize) {
        minimizeMainWindow(state);
    } else if (id == IdSimpleWindowMaximize) {
        ShowWindow(window, IsZoomed(window) ? SW_RESTORE : SW_MAXIMIZE);
    } else if (id == IdSimpleWindowClose) {
        userCloseMainWindow(state);
}
}

}  // namespace kiki::gadget_app
