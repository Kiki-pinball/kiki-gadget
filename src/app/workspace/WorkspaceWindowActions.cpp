#include "WorkspaceWindowOperations.h"
#include "TopperDisplay.h"
#include "modules/launchpad/artwork/DndTopperArtwork.h"
#include "modules/workspace/presentation/ToolkitButtonPress.h"

namespace kiki::native::workspace {

bool gameHasTopper(const Windows::Impl *owner) {
    if (owner && (artwork::needsDndTopperPhotos(owner->playfieldSettings.profileId) ||
                  artwork::venomTopper(owner->playfieldSettings.profileId))) return true;
    if (!owner || owner->gameTitle == L"No table selected") return false;
    playfield::Layout layout;
    std::wstring ignored;
    if (!owner->tableDirectory.empty() &&
        playfield::loadForTable(owner->tableDirectory, &layout, nullptr,
                                &ignored) &&
        playfield::topperOverlayIndex(layout) >= 0)
        return true;
    layout = {};
    return playfield::loadBuiltInForTable(owner->gameTitle, &layout, nullptr,
                                           &ignored) &&
           playfield::topperOverlayIndex(layout) >= 0;
}

void Windows::setGameScope(const std::wstring &scope,
                           const std::wstring &title,
                           const std::wstring &tableDirectory,
                           const std::wstring &runtimeIdentity,
                           const LaunchSettings &gameSettings,
                           const std::wstring &tableFile,
                           const std::string &playfieldModel,
                           std::shared_ptr<const playfield_bundles::GamePaths> playfieldGames) {
    impl_->topperTable = tableFile;
    impl_->playfieldGames = std::move(playfieldGames);
    impl_->playfieldModel = playfieldModel;
    const std::wstring nextScope = scope.empty() ? L"global" : scope;
    const std::wstring nextTitle = title.empty() ? L"No table selected" : title;
    const auto &previous = impl_->playfieldSettings;
    if (impl_->scope == nextScope && impl_->gameTitle == nextTitle &&
        impl_->tableDirectory == tableDirectory && impl_->runtimeIdentity == runtimeIdentity &&
        previous.profileId == gameSettings.profileId && previous.gamePath == gameSettings.gamePath &&
        previous.sysrootPath == gameSettings.sysrootPath && previous.statePath == gameSettings.statePath &&
        previous.runtimePath == gameSettings.runtimePath && previous.openH264Path == gameSettings.openH264Path &&
        previous.runtimeOptions == gameSettings.runtimeOptions && previous.nodeLcdBankPath == gameSettings.nodeLcdBankPath && previous.videoDecode == gameSettings.videoDecode &&
        previous.debugLogs == gameSettings.debugLogs) {
        refreshTopperRuntimeControls(impl_->context(Kind::Topper));
        return;
    }
    const bool sourceChanged = impl_->scope != nextScope || impl_->runtimeIdentity != runtimeIdentity ||
        impl_->tableDirectory != tableDirectory || previous.profileId != gameSettings.profileId;
    if (sourceChanged) {
        // Release using the old scope, even when the table name did not change.
        releaseSwitches();
        impl_->context(Kind::Switches)->switchBindings.clear();
    }
    impl_->scope = nextScope;
    impl_->gameTitle = nextTitle;
    impl_->tableDirectory = tableDirectory;
    impl_->runtimeIdentity = runtimeIdentity;
    impl_->playfieldSettings = gameSettings;
    impl_->switchHistory.setGame(tableDirectory, gameSettings.profileId);
    impl_->ledReplay.setGame(tableDirectory, impl_->gameTitle, gameSettings);
    for (auto &context : impl_->contexts) if (context.window) {
        const std::wstring caption = workspace_title::taskbarTitle(
            windowRole(context.kind), impl_->gameTitle);
        SetWindowTextW(context.window, caption.c_str());
        InvalidateRect(context.window, nullptr, FALSE);
    }
    // A library click must not read layouts, load the decoder and decode four
    // full playfield images for tools the user has never opened. Creation or
    // activation loads the current scope when a hidden tool is next needed.
    for (const auto kind : {Kind::Lights, Kind::Topper, Kind::Expression,
                            Kind::Switches, Kind::Mechanisms}) {
        auto *context = impl_->context(kind);
        if (context->window && IsWindowVisible(context->window)) loadPlayfield(context);
    }
    impl_->expressionLightingAvailable = gameHasExpressionLighting(impl_.get());
    auto *palette = impl_->context(Kind::Palette);
    if (palette->window) {
        SetWindowTextW(GetDlgItem(palette->window, IdPaletteGame), impl_->gameTitle.c_str());
        HWND expression = GetDlgItem(palette->window, IdPaletteExpression);
        if (expression)
            ShowWindow(expression, impl_->expressionLightingAvailable ? SW_SHOW : SW_HIDE);
        layout(palette);
    }
    auto *topper = impl_->context(Kind::Topper);
    refreshTopperRuntimeControls(topper);
    auto *playtests = impl_->context(Kind::Playtests);
    if (playtests->window) reloadPlaytests(playtests);
}

void Windows::showRom() {
    auto *rom = impl_->context(Kind::Rom);
    if (rom->window && !IsWindowVisible(rom->window))
        DestroyWindow(rom->window);
    HWND window = impl_->create(Kind::Rom);
    if (window) { ShowWindow(window, SW_SHOWNORMAL); SetForegroundWindow(window); }
}

void Windows::showPalette() {
    if (impl_->settings && !impl_->settings->autoOpenToolkit) return;
    impl_->showAutomatically(Kind::Palette);
}

void Windows::showPinnedPaletteForVpxSession() {
    if (impl_->settings && !impl_->settings->autoOpenToolkit) return;
    impl_->showAutomatically(Kind::Palette, /*pinByDefault=*/true);
}

void Windows::togglePalette() {
    impl_->toggle(Kind::Palette);
}

bool Windows::paletteVisible() const {
    const auto *palette = impl_->context(Kind::Palette);
    return palette->window && IsWindowVisible(palette->window);
}

bool Windows::anyVisible() const {
    if (impl_->performance.active()) return true;
    if (layoutViewsActive()) return true;
    for (const auto &context : impl_->contexts)
        if (context.window && IsWindowVisible(context.window)) return true;
    return impl_->guestSystem.visible() || impl_->insiderConnected.visible() ||
           impl_->ledReplay.visible() || impl_->liveLog.visible() || impl_->switchHistory.visible();
}

void Windows::showLiveLog(const std::wstring &path) {
    impl_->liveLog.show(path);
}

void Windows::setRunInVpxAction(const wchar_t *label, bool enabled) {
    impl_->runInVpxLabel = label;
    impl_->runInVpxEnabled = enabled;
    for (auto &context : impl_->contexts) if (context.kind == Kind::Palette && context.window) {
        SetWindowTextW(GetDlgItem(context.window, IdPaletteLaunchVpx), label);
        EnableWindow(GetDlgItem(context.window, IdPaletteLaunchVpx), enabled);
    }
}

void Windows::showTool(ToolWindow window) {
    if (window == ToolWindow::Performance) {
        impl_->performance.toggle(*impl_->paths, impl_->settings->launchpadPalette,
            impl_->settings->toolkitAlwaysOnTop, nullptr);
        return;
    }
    if (window == ToolWindow::GuestSystem) {
        impl_->guestSystem.show();
        return;
    }
    if (window == ToolWindow::InsiderConnected) {
        impl_->insiderConnected.show();
        return;
    }
    if (window == ToolWindow::LedReplay) {
        openLayoutEditor(impl_->context(Kind::Lights), L"replay");
        return;
    }
    if (window == ToolWindow::Expression) {
        impl_->show(Kind::Expression);
        return;
    }

    const Kind kind = static_cast<Kind>(static_cast<int>(Kind::Switches) +
                                        static_cast<int>(window));
    impl_->show(kind);
}

void Windows::showLedReplayLog(const std::wstring &path) {
    impl_->ledReplay.openLog(path);
    openLayoutEditor(impl_->context(Kind::Lights), L"replay");
}

void toggleTool(Windows::Impl *owner, ToolWindow window) {
    if (!owner) return;
    if (window == ToolWindow::Performance) {
        owner->performance.toggle(*owner->paths, owner->settings->launchpadPalette,
            owner->settings->toolkitAlwaysOnTop, owner->foregroundAtPress());
        return;
    }
    // Both module windows re-show an open window in front, so show() serves
    // the press rule's Show and BringToFront alike.
    if (window == ToolWindow::GuestSystem) {
        auto &guest = owner->guestSystem;
        const auto press = toolkit_button::press(
            1, guest.visible(), guest.inFront(owner->foregroundAtPress()));
        if (press == toolkit_button::Press::Hide) guest.close();
        else guest.show();
        return;
    }
    if (window == ToolWindow::InsiderConnected) {
        // Insider Connected opens its players window and may add a monitor
        // window beside it; the press treats the pair as one tool.
        auto &insider = owner->insiderConnected;
        const auto press = toolkit_button::press(
            1, insider.visible(), insider.inFront(owner->foregroundAtPress()));
        if (press == toolkit_button::Press::Hide) insider.close();
        else insider.show();
        return;
    }
    if (window == ToolWindow::LedReplay) {
        toggleLayoutEditor(owner->context(Kind::Lights), L"replay");
        return;
    }
    if (window == ToolWindow::Expression) {
        owner->toggle(Kind::Expression);
        return;
    }

    const Kind kind = static_cast<Kind>(static_cast<int>(Kind::Switches) +
                                        static_cast<int>(window));
    if (kind == Kind::SecondDisplay && owner->liveTopperReady) owner->cycleScreen();
    else owner->toggle(kind);
}

void Windows::toggleTool(ToolWindow window) {
    ::kiki::native::workspace::toggleTool(impl_.get(), window);
}

void Windows::noteActivated(HWND previouslyForeground) {
    impl_->activatedFrom = previouslyForeground;
}

bool Windows::secondScreenAvailable() const {
    return impl_->secondScreenAvailable();
}

bool Windows::secondScreenVisible() const {
    const auto *screen = impl_->context(Kind::SecondDisplay);
    return screen->window && IsWindowVisible(screen->window);
}

const wchar_t *Windows::Impl::secondScreenAction() {
    const bool shown = IsWindowVisible(context(Kind::SecondDisplay)->window);
    if (!liveTopperReady || !runtime) return shown ? L"2nd Screen: On" : L"2nd Screen: Off";
    return actionLabel(topperAction(shown, artwork::venomTopper(runtime->profileId()), bareScreen));
}

const wchar_t *Windows::secondScreenAction() const {
    return impl_->secondScreenAction();
}

void Windows::Impl::cycleScreen() {
    if (!secondScreenAvailable()) return;
    if (!liveTopperReady) { toggle(Kind::SecondDisplay); return; }
    auto *screen = context(Kind::SecondDisplay);
    secondDisplayAutoShown = true;
    const auto action = topperAction(IsWindowVisible(screen->window),
                                     artwork::venomTopper(runtime->profileId()), bareScreen);
    bareScreen = action == DisplayAction::ScreenOnly;
    if (action == DisplayAction::ShowTopper) show(Kind::SecondDisplay);
    else if (!bareScreen) {
        savePlacement(screen);
        ShowWindow(screen->window, SW_HIDE);
    }
    if (screen->window) InvalidateRect(screen->window, nullptr, FALSE);
}

void Windows::toggleSecondScreen() {
    impl_->cycleScreen();
}

}  // namespace kiki::native::workspace
