#include "WorkspaceWindowOperations.h"
#include "LiveTopper.h"

namespace kiki::native::workspace {

// The UI paints placeholders, exposure changes and non-ROM artwork. Once a
// live window is bound the presenter drives its frames independently.
static void present(Context *context, bool changed) {
    const HWND window = context->window;
    if (!window || !IsWindowVisible(window) || IsIconic(window)) return;
    if (context->nextFrameRetry && GetTickCount64() < context->nextFrameRetry) return;
    if (changed || context->nextFrameRetry) InvalidateRect(window, nullptr, FALSE);
    if (GetUpdateRect(window, nullptr, FALSE)) UpdateWindow(window);
}

void Windows::presentPrimary() {
    if (impl_) present(impl_->context(Kind::Rom), true);
}

static void presentSecondary(Windows::Impl *owner) {
    auto *second = owner->context(Kind::SecondDisplay);
    if (!second->window || !IsWindowVisible(second->window) || IsIconic(second->window)) return;
    const auto &topper = owner->liveTopper;
    bool changed = false;
    if (!(owner->runtime && owner->runtime->presenting(true)) &&
        !(topper && topper->dnd && owner->liveTopperReady && !owner->bareScreen)) {
        const auto frame = owner->runtime ? owner->runtime->secondaryDisplaySnapshot() : nullptr;
        const auto sequence = frame ? frame->sequence : 0;
        changed = second->lastSecondarySequence != sequence;
        second->lastSecondarySequence = sequence;
    }
    present(second, changed);
}

void Windows::refresh(bool displayChanged) {
    if (!anyVisible() && !impl_->liveTopper) {
        refreshLayoutViews(impl_.get());
        impl_->performance.refresh(impl_->settings ? impl_->settings->launchpadPalette : L"purple");
        return;
    }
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
            context.nextFrameRetry = 0;
            context.lastSecondarySequence = 0;
            if (context.window && context.kind == Kind::Playtests)
                reloadPlaytests(&context);
            if (context.window && usesNativeFrame(context.kind))
                InvalidateRect(context.window, nullptr, FALSE);
        }
    }
    present(display, displayChanged);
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
            impl_->showAutomatically(Kind::SecondDisplay);
        }
    }
    presentSecondary(impl_.get());
    const remote::Snapshot remoteState = impl_->remoteSession
        ? impl_->remoteSession->connectionState() : remote::Snapshot{};
    const bool attachmentChanged = remoteState.connected != impl_->wasAttached ||
        remoteState.sessionGeneration != impl_->lastAttachment;
    impl_->wasAttached = remoteState.connected;
    impl_->lastAttachment = remoteState.sessionGeneration;
    const bool remoteChanged = attachmentChanged || remoteState.sequence != impl_->lastRemoteSequence;
    impl_->lastRemoteSequence = remoteState.sequence;
    const std::wstring palette = impl_->settings
        ? impl_->settings->launchpadPalette : L"purple";
    const bool paletteChanged = palette != impl_->lastPalette;
    if (paletteChanged) impl_->lastPalette = palette;
    for (auto &context : impl_->contexts)
        if (context.window && IsWindowVisible(context.window)) {
            if (paletteChanged && usesNativeFrame(context.kind))
                InvalidateRect(context.window, nullptr, FALSE);
            if (paletteChanged && !usesNativeFrame(context.kind)) {
                refreshThemeBrushes(&context);
                applyToolChrome(&context);
                RedrawWindow(context.window, nullptr, nullptr,
                             RDW_INVALIDATE | RDW_ALLCHILDREN |
                                 RDW_UPDATENOW | RDW_NOERASE);
            }
            if (context.kind == Kind::Palette) {
                setTextIfChanged(GetDlgItem(context.window, IdPaletteGame), impl_->gameTitle.c_str());
                bool relayout = updatePaletteSession(&context);
                try {
                    if (const auto result = impl_->expressionLookup.take()) {
                        if (result->elapsed >= 100 && impl_->launchSettings && impl_->launchSettings->debugLogs)
                            impl_->logLine(L"Expression layout worker elapsed_ms=" + std::to_wstring(result->elapsed));
                        if (result->available) {
                            ShowWindow(GetDlgItem(context.window, IdPaletteExpression), SW_SHOWNA);
                            relayout = true;
                        }
                    }
                } catch (const std::exception &) {
                    impl_->logLine(L"Could not read the Expression Lighting layout.");
                }
                const bool romRunning =
                    impl_->runtime && impl_->runtime->running();
                HWND topperTest = GetDlgItem(context.window, IdPaletteTopper);
                if (topperTest &&
                    (IsWindowVisible(topperTest) != FALSE) != romRunning) {
                    ShowWindow(topperTest, romRunning ? SW_SHOW : SW_HIDE);
                    relayout = true;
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
                    relayout = true;
                }
                const std::wstring clock = sessionClockText(impl_.get());
                setTextIfChanged(GetDlgItem(context.window, IdPaletteClock),
                                 clock.c_str());

                if (relayout) layout(&context);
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
                if (attachmentChanged || now - context.lastChartPoll >= 200) {
                    context.lastChartPoll = now;
                    updateCharts(
                        &context, liveDeviceSnapshot(&context, remoteState));
                    InvalidateRect(context.window, nullptr, FALSE);
                }
            } else if (context.kind == Kind::Playtests) {
                servicePlaytest(&context);
                refreshCheckpointControls(&context);
            }
            // The per-view comparisons above already invalidate changed rows.
            // Attachment changes also affect empty-state text with no rows.
            if (context.kind == Kind::Lights || context.kind == Kind::Expression ||
                context.kind == Kind::Topper || context.kind == Kind::Mechanisms ||
                context.kind == Kind::Switches) {
                if (attachmentChanged) InvalidateRect(context.window, nullptr, FALSE);
                if (!IsIconic(context.window) && GetUpdateRect(context.window, nullptr, FALSE))
                    UpdateWindow(context.window);
            }
        }
    refreshLayoutViews(impl_.get());
    impl_->performance.refresh(impl_->settings ? impl_->settings->launchpadPalette : L"purple");
    impl_->guestSystem.refresh();
    impl_->insiderConnected.refresh();
    impl_->ledReplay.refresh();
    impl_->liveLog.refresh();
    impl_->switchHistory.refresh();
    if (const auto *switches = impl_->context(Kind::Switches); switches->window)
        tool_chrome::setTextIfChanged(GetDlgItem(switches->window, IdSwitchHistory),
            impl_->switchHistory.visible() ? L"History: On" : L"History: Off");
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
