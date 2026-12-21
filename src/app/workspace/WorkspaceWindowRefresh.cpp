#include "WorkspaceWindowOperations.h"
#include "LiveTopper.h"

namespace kiki::native::workspace {

void Windows::refresh(bool displayChanged) {
    impl_->performance.refresh(impl_->settings ? impl_->settings->launchpadPalette : L"purple");
    refreshLayoutViews(impl_.get());
    if (!anyVisible() && !impl_->liveTopper) return;
    auto *display = impl_->context(Kind::Rom);
    if (display->window && display->romControls && (!localRomActive(display) ||
        display->romControlsSession != impl_->runtime->sessionId()))
        setRomControls(display, false);
    const bool starting = impl_->playtestGameStarting && impl_->playtestGameStarting();
    if (starting != impl_->lastGameStarting) {
        impl_->lastGameStarting = starting;
        for (auto &context : impl_->contexts)
            if (context.window && usesNativeFrame(context.kind))
                InvalidateRect(context.window, nullptr, FALSE);
    }
    // Runtime workers collect electrical and display-text observations even
    // during native move/resize loops. UI refresh only consumes their caches;
    // explicit causal bookmarks retain their synchronous drain when needed.
    impl_->guestSystem.refresh();
    impl_->insiderConnected.refresh();
    impl_->ledReplay.refresh();
    impl_->liveLog.refresh();
    impl_->switchHistory.refresh();
    if (const auto *switches = impl_->context(Kind::Switches); switches->window)
        tool_chrome::setTextIfChanged(GetDlgItem(switches->window, IdSwitchHistory),
            impl_->switchHistory.visible() ? L"History: On" : L"History: Off");
    const std::uint64_t runtimeSessionId =
        impl_->runtime ? impl_->runtime->sessionId() : 0;
    if (runtimeSessionId != impl_->lastRuntimeSessionId) {
        releaseBrowserSwitches(impl_.get(), true);
        impl_->lastRuntimeSessionId = runtimeSessionId;
        impl_->runtimeSessionStartedAt =
            runtimeSessionId && impl_->runtime && impl_->runtime->running()
                ? GetTickCount64() : 0;
        impl_->secondDisplayAutoShown = false;
        impl_->liveTopper.reset();
        impl_->liveTopperReady = false;
        impl_->nextTopperCheck = 0;
        impl_->bareScreen = false;
        impl_->topperLoadReported = false;
        for (auto &context : impl_->contexts) {
            context.heldSwitches.clear();
            context.pulsingSwitches.clear();
            if (context.playtestRunner)
                context.playtestRunner->abandonBecauseSessionChanged();
            context.checkpointNames.clear();
            context.lastSecondarySequence = 0;
            if (context.window && context.kind == Kind::Playtests)
                reloadPlaytests(&context);
            if (context.window && usesNativeFrame(context.kind))
                InvalidateRect(context.window, nullptr, FALSE);
        }
    }
    const auto now = GetTickCount64();
    auto &topper = impl_->liveTopper;
    if (impl_->runtime && impl_->runtime->running() && impl_->runtime->hasFittedTopper() && impl_->paths) {
        if (!topper && now >= impl_->nextTopperCheck) {
            impl_->nextTopperCheck = now + 2000;
            const auto profile = impl_->runtime->profileId();
            const bool dnd = artwork::needsDndTopperPhotos(profile);
            const std::filesystem::path data(impl_->paths->dataRoot);
            std::error_code ec;
            if ((dnd && std::filesystem::is_regular_file(data / L"assets/dnd_topper/.complete", ec)) ||
                artwork::venomTopper(profile)) {
                try {
                    auto next = std::make_shared<LiveTopper>();
                    next->dnd = dnd;
                    next->loading = std::async(std::launch::async, LiveTopper::load, data, dnd, impl_->topperTable);
                    topper = std::move(next);
                } catch (const std::exception &) {
                    impl_->logLine(L"Could not start the topper artwork reader.");
                }
            }
        }
        const HWND display = impl_->context(Kind::SecondDisplay)->window;
        const bool visible = display && IsWindowVisible(display) && !IsIconic(display);
        if (topper && topper->update(impl_->runtime, now, visible)) {
            impl_->liveTopperReady = topper->ready();
            if (!impl_->liveTopperReady) {
                if (!impl_->topperLoadReported)
                    impl_->logLine(L"No usable live topper frame. Keeping the ROM display available.");
                impl_->topperLoadReported = true;
                topper.reset();
                impl_->nextTopperCheck = now + 10000;
            } else if (!topper->announced) {
                topper->announced = true;
                impl_->logLine(topper->dnd ? L"D&D live chest and lighting ready." :
                    L"Venom live frame ready: " + topper->scene.framePath);
            }
            if (visible) InvalidateRect(display, nullptr, FALSE);
        }
    } else if (topper) {
        topper.reset();
        impl_->liveTopperReady = false;
        const auto window = impl_->context(Kind::SecondDisplay)->window;
        if (window) InvalidateRect(window, nullptr, FALSE);
    }
    // Show a live topper or secondary display only while the ROM is visible, and
    // only once per session, so the user can close it and keep it closed.
    if (impl_->runtime && impl_->runtime->running() &&
        !impl_->secondDisplayAutoShown &&
        impl_->secondScreenAvailable()) {
        Context *rom = impl_->context(Kind::Rom);
        if (rom->window && IsWindowVisible(rom->window)) {
            impl_->secondDisplayAutoShown = true;
            impl_->show(Kind::SecondDisplay);
        }
    }
    const remote::Snapshot remoteState = impl_->remoteSession
        ? impl_->remoteSession->snapshot() : remote::Snapshot{};
    const bool remoteChanged =
        remoteState.sequence != impl_->lastRemoteSequence;
    impl_->lastRemoteSequence = remoteState.sequence;
    const std::wstring palette = impl_->settings
        ? impl_->settings->launchpadPalette : L"purple";
    const bool paletteChanged = palette != impl_->lastPalette;
    if (paletteChanged) impl_->lastPalette = palette;
    for (auto &context : impl_->contexts)
        if (context.window && IsWindowVisible(context.window)) {
            if (paletteChanged && !usesNativeFrame(context.kind)) {
                refreshThemeBrushes(&context);
                applyToolChrome(&context);
                RedrawWindow(context.window, nullptr, nullptr,
                             RDW_INVALIDATE | RDW_ALLCHILDREN |
                                 RDW_UPDATENOW | RDW_NOERASE);
            }
            if (context.kind == Kind::Palette) {
                setTextIfChanged(GetDlgItem(context.window, IdPaletteGame), impl_->gameTitle.c_str());
                if (updatePaletteSession(&context)) layout(&context);
                const bool romRunning =
                    impl_->runtime && impl_->runtime->running();
                HWND topperTest = GetDlgItem(context.window, IdPaletteTopper);
                if (topperTest &&
                    (IsWindowVisible(topperTest) != FALSE) != romRunning) {
                    ShowWindow(topperTest, romRunning ? SW_SHOW : SW_HIDE);
                    layout(&context);
                }
                HWND expression =
                    GetDlgItem(context.window, IdPaletteExpression);
                if (expression &&
                    (IsWindowVisible(expression) != FALSE) !=
                        impl_->expressionLightingAvailable) {
                    ShowWindow(expression, impl_->expressionLightingAvailable
                                               ? SW_SHOW : SW_HIDE);
                    layout(&context);
                }
                const bool twoScreens = impl_->secondScreenAvailable();
                HWND secondScreen =
                    GetDlgItem(context.window, IdPaletteSecondScreen);
                if (secondScreen && twoScreens)
                    setTextIfChanged(secondScreen, impl_->liveTopperReady ?
                        impl_->secondScreenAction() : L"Second Screen");
                if (secondScreen &&
                    (IsWindowVisible(secondScreen) != FALSE) != twoScreens) {
                    ShowWindow(secondScreen, twoScreens ? SW_SHOW : SW_HIDE);
                    layout(&context);
                }
                const std::wstring clock = sessionClockText(impl_.get());
                setTextIfChanged(GetDlgItem(context.window, IdPaletteClock),
                                 clock.c_str());

            } else if (context.kind == Kind::Switches) {
                HWND ownership = GetDlgItem(context.window, IdOwnership);
                setTextIfChanged(ownership,
                    remoteState.connected
                        ? (remoteState.ownsSwitchInput
                               ? L"Follow table" : L"Control switches")
                        : L"Local session controls");
                setEnabledIfChanged(ownership, remoteState.connected);
                const ULONGLONG now = GetTickCount64();
                if (remoteChanged || now - context.lastSwitchPoll >= 100) {
                    context.lastSwitchPoll = now;
                    refreshSwitchMatrix(&context);
                }
            } else if (context.kind == Kind::Lights) {
                const ULONGLONG now = GetTickCount64();
                if (remoteChanged || now - context.lastLampPoll >= 100) {
                    context.lastLampPoll = now;
                    std::vector<remote::DeviceState> next = liveLamps(&context);
                    if (!sameDeviceRows(context.lampRows, next)) {
                        context.lampRows = std::move(next);
                        InvalidateRect(context.window, nullptr, FALSE);
                    }
                }
            } else if (context.kind == Kind::Expression) {
                const ULONGLONG now = GetTickCount64();
                if (remoteChanged || now - context.lastLampPoll >= 100) {
                    context.lastLampPoll = now;
                    std::vector<remote::DeviceState> next =
                        liveTopperLamps(&context);
                    if (!sameDeviceRows(context.lampRows, next)) {
                        context.lampRows = std::move(next);
                        InvalidateRect(context.window, nullptr, FALSE);
                    }
                }
            } else if (context.kind == Kind::Topper) {
                const ULONGLONG now = GetTickCount64();
                if (remoteChanged || now - context.lastLampPoll >= 100) {
                    context.lastLampPoll = now;
                    std::vector<remote::DeviceState> lamps =
                        liveTopperLamps(&context);
                    std::vector<remote::DeviceState> servos =
                        liveTopperServos(&context, remoteState);
                    if (!sameDeviceRows(context.lampRows, lamps) ||
                        !sameDeviceRows(context.deviceRows, servos)) {
                        context.lampRows = std::move(lamps);
                        context.deviceRows = std::move(servos);
                        InvalidateRect(context.window, nullptr, FALSE);
                    }
                }
            } else if (context.kind == Kind::Mechanisms) {
                const ULONGLONG now = GetTickCount64();
                if (remoteChanged || now - context.lastDevicePoll >= 100) {
                    context.lastDevicePoll = now;
                    auto next = liveMechanisms(&context, remoteState);
                    if (!sameDeviceRows(context.deviceRows, next)) {
                        context.deviceRows = std::move(next);
                        InvalidateRect(context.window, nullptr, FALSE);
                    }
                }
            } else if (context.kind == Kind::Devices) {
                const ULONGLONG now = GetTickCount64();
                if (remoteChanged || now - context.lastDevicePoll >= 100) {
                    context.lastDevicePoll = now;
                    populateDeviceList(
                        &context, liveDeviceSnapshot(&context, remoteState));
                }
            } else if (context.kind == Kind::Charts) {
                const ULONGLONG now = GetTickCount64();
                if (remoteChanged || now - context.lastChartPoll >= 200) {
                    context.lastChartPoll = now;
                    updateCharts(
                        &context, liveDeviceSnapshot(&context, remoteState));
                    InvalidateRect(context.window, nullptr, FALSE);
                }
            } else if (context.kind == Kind::Playtests) {
                servicePlaytest(&context);
                refreshCheckpointControls(&context);
            } else if (context.kind == Kind::SecondDisplay &&
                       !(topper && topper->dnd && impl_->liveTopperReady)) {
                const auto snapshot = impl_->runtime
                    ? impl_->runtime->secondaryDisplaySnapshot() : nullptr;
                const std::uint64_t sequence =
                    snapshot ? snapshot->sequence : 0;
                if (sequence != context.lastSecondarySequence) {
                    context.lastSecondarySequence = sequence;
                    InvalidateRect(context.window, nullptr, FALSE);
                }
            }
            const bool shouldPaint =
                (context.kind == Kind::Rom && displayChanged) ||
                (context.kind != Kind::Rom &&
                 context.kind != Kind::Palette &&
                 context.kind != Kind::Switches &&
                 context.kind != Kind::Lights &&
                 context.kind != Kind::SecondDisplay && remoteChanged);
            if (shouldPaint) InvalidateRect(context.window, nullptr, FALSE);
        }
}

void Windows::releaseSwitches() {
    if (!impl_) return;
    releaseBrowserSwitches(impl_.get());
    Context *context = impl_->context(Kind::Switches);
    if (context->window) releaseRequestedSwitches(context);
    Context *rom = impl_->context(Kind::Rom);
    if (rom->window) releaseRequestedSwitches(rom);
}

void Windows::closeAll() {
    if (!impl_) return;
    releaseSwitches();
    impl_->guestSystem.close();
    impl_->insiderConnected.close();
    impl_->ledReplay.close();
    impl_->liveLog.close();
    impl_->switchHistory.close();
    for (auto &context : impl_->contexts) {
        if (!context.window) continue;
        if (context.kind == Kind::Playtests)
            releasePlaytestSwitches(&context);
        impl_->savePlacement(&context);
        DestroyWindow(context.window);
    }
}

}  // namespace kiki::native::workspace
