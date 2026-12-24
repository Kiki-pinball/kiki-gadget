#include "WorkspaceWindowOperations.h"

namespace kiki::native::workspace {

std::wstring Windows::actOnPlayer(ic_player_window::PlayerAction action, const std::string &uuid) {
    return impl_->insiderConnected.act(action, uuid);
}

void Windows::setAvatarDownload(ic_player_window::AvatarDownload download) {
    impl_->insiderConnected.setAvatarDownload(std::move(download));
}

void Windows::setPlaytestGameActions(
    std::function<bool(const playtest::Scenario &, std::wstring *)> select,
    std::function<void()> start, std::function<bool()> starting) {
    impl_->selectPlaytestGame = std::move(select);
    impl_->startPlaytestGame = std::move(start);
    impl_->playtestGameStarting = std::move(starting);
}

void Windows::setRuntime(RuntimeHost *runtime) {
    impl_->runtime = runtime;
    impl_->advancedSession->setLocalRuntime(runtime);
    if (runtime) runtime->setDisplayWake([window = impl_->mainWindow] {
        return PostMessageW(window, kDisplayReadyMessage, 0, 0) != FALSE;
    });
}

Windows::Windows() : impl_(std::make_unique<Impl>()) {}

Windows::~Windows() {
    stopLayoutEditor();
    closeAll();
    // Context owns GDI+ images. Destroy the contexts while GDI+ is still
    // alive; shutting the subsystem down first makes Image::~Image() crash
    // during normal application teardown after the playfield has been used.
    const ULONG_PTR gdiplusToken = impl_ ? impl_->gdiplusToken : 0;
    impl_.reset();
    if (gdiplusToken) Gdiplus::GdiplusShutdown(gdiplusToken);
}

bool Windows::initialize(HINSTANCE instance, HWND mainWindow,
                         const PortablePaths *paths,
                         workbench::Settings *settings,
                         LaunchSettings *launchSettings,
                         const std::wstring *selectedGameStatePath,
                         const std::wstring *selectedGameProfileId,
                         RuntimeHost *runtime, remote::Session *remoteSession,
                         SessionLog *log,
                         std::wstring *error) {
    impl_->instance = instance;
    impl_->mainWindow = mainWindow;
    impl_->paths = paths;
    impl_->settings = settings;
    impl_->launchSettings = launchSettings;
    impl_->runtime = runtime;
    impl_->remoteSession = remoteSession;
    impl_->advancedSession = std::make_unique<advanced_session::Session>(
        runtime, remoteSession);
    impl_->log = log;
    Gdiplus::GdiplusStartupInput gdiplusInput;
    if (Gdiplus::GdiplusStartup(&impl_->gdiplusToken, &gdiplusInput,
                                nullptr) != Gdiplus::Ok) {
        if (error) *error = L"Windows could not initialize PNG artwork support.";
        return false;
    }
    for (size_t index = 0; index < impl_->contexts.size(); ++index) {
        impl_->contexts[index].owner = impl_.get();
        impl_->contexts[index].kind = static_cast<Kind>(index);
    }
    auto *playtests = impl_->context(Kind::Playtests);
    playtests->playtestRunner = std::make_unique<playtest::Runner>(
        playtest::RunnerOperations{
            [playtests] {
                return playtests->owner->advancedSession &&
                    playtests->owner->advancedSession->state().mode !=
                        advanced_session::Mode::None;
            },
            [playtests](const std::wstring &manualId, bool closed,
                        std::wstring *failure) {
                return playtests->owner->advancedSession &&
                    playtests->owner->advancedSession->setSwitch(
                        manualId, closed, failure);
            },
            [playtests](const std::wstring &name, std::wstring *failure) {
                return playtests->owner->advancedSession &&
                    playtests->owner->advancedSession->saveCheckpoint(
                        name, failure);
            },
            [playtests](const std::wstring &name, std::wstring *failure) {
                const bool restored = playtests->owner->advancedSession &&
                    playtests->owner->advancedSession->restoreCheckpoint(
                        name, failure);
                if (restored && playtests->owner->advancedSession->localRuntime()) {
                    // This runner owns the rewind; external session changes
                    // must still cancel it in the normal refresh path.
                    acknowledgePlaytestSession(playtests);
                    playtests->owner->runtime->serviceOutputChanges();
                }
                return restored;
            },
            [playtests](const std::wstring &name, std::wstring *failure) {
                return playtests->owner->advancedSession &&
                    playtests->owner->advancedSession->dropCheckpoint(
                        name, failure);
            },
            [playtests] {
                return playtests->owner->advancedSession
                    ? playtests->owner->advancedSession->outputChangeCursor()
                    : 0;
            },
            [playtests](std::uint64_t afterSequence) {
                std::vector<playtest::ObservedOutputChange> result;
                if (!playtests->owner->advancedSession) return result;
                for (const advanced_session::OutputChange &change :
                     playtests->owner->advancedSession->outputChangesAfter(
                         afterSequence))
                    result.push_back({change.sequence, change.kind,
                                      change.manualId, change.name,
                                      change.value});
                return result;
            },
            [playtests] {
                return playtests->owner->advancedSession
                    ? playtests->owner->advancedSession->displayTextCursor()
                    : 0;
            },
            [playtests](std::uint64_t afterSequence) {
                std::vector<playtest::ObservedDisplayTextSnapshot> result;
                if (!playtests->owner->advancedSession) return result;
                for (const advanced_session::DisplayTextSnapshot &snapshot :
                     playtests->owner->advancedSession->displayTextAfter(
                         afterSequence))
                    result.push_back({snapshot.sequence, snapshot.items, snapshot.ordered});
                return result;
            },
            [playtests](playtest::ObservedStartDiagnostics *diagnostics,
                        std::wstring *failure) {
                if (!diagnostics || !playtests->owner->advancedSession)
                    return false;
                advanced_session::StartDiagnostics source;
                if (!playtests->owner->advancedSession->startDiagnostics(
                        &source, failure)) return false;
                diagnostics->phaseMask = source.phaseMask;
                diagnostics->devices.clear();
                for (const advanced_session::BallDeviceCount &device :
                     source.devices)
                    diagnostics->devices.push_back(
                        {device.index, device.count, device.name});
                return true;
            },
            [playtests](const std::wstring &kind,
                        const std::wstring &identity, double *value,
                        std::wstring *failure) {
                return playtests->owner->advancedSession &&
                    playtests->owner->advancedSession->currentOutputValue(
                        kind, identity, value, failure);
            },
            [playtests](playtest::ObservedScenarioHealth *health,
                        std::wstring *failure) {
                if (!health || !playtests->owner->advancedSession)
                    return false;
                advanced_session::ScenarioHealth source;
                if (!playtests->owner->advancedSession->scenarioHealth(
                        &source, failure)) return false;
                health->conclusive = source.conclusive;
                health->losses = std::move(source.losses);
                return true;
            },
            [playtests](const std::wstring &tag,
                        playtest::ObservedProfileProbe *probe,
                        std::wstring *failure) {
                if (!probe || !playtests->owner->advancedSession)
                    return false;
                advanced_session::ProfileProbe source;
                if (!playtests->owner->advancedSession->profileProbe(
                        tag, &source, failure)) return false;
                probe->conclusive = source.conclusive;
                probe->found = source.found;
                probe->valid = source.valid;
                probe->value = source.value;
                probe->label = std::move(source.label);
                return true;
            },
            [playtests](const std::wstring &manualId,
                        std::wstring *failure) {
                return playtests->owner->advancedSession &&
                    playtests->owner->advancedSession
                        ->switchDiagnosticsAvailable(manualId, failure);
            },
            [playtests](const std::vector<playtest::OutputCondition> &conditions,
                        std::vector<double> *values,
                        std::wstring *failure) {
                if (!playtests->owner->advancedSession) return false;
                std::vector<advanced_session::OutputQuery> queries;
                queries.reserve(conditions.size());
                for (const playtest::OutputCondition &condition : conditions)
                    queries.push_back({condition.kind, condition.identity});
                return playtests->owner->advancedSession->currentOutputValues(
                    queries, values, failure);
            },
            [playtests] {
                auto *local = playtests->owner->advancedSession
                    ? playtests->owner->advancedSession->localRuntime() : nullptr;
                if (!local) return false;
                local->serviceOutputChanges();
                return local->outputLevelsAvailable();
            },
            [playtests](const std::wstring &manualId, bool *closed,
                        std::wstring *failure) {
                return playtests->owner->advancedSession &&
                    playtests->owner->advancedSession->switchVisible(
                        manualId, closed, failure);
            },
            [playtests](std::uint64_t after,
                        std::vector<playtest::ObservedOutputChange> *changes,
                        std::wstring *failure) {
                if (!playtests->owner->advancedSession) return false;
                std::vector<advanced_session::OutputChange> source;
                if (!playtests->owner->advancedSession->readOutputChangesAfter(
                        after, &source, failure)) return false;
                changes->clear();
                for (const auto &change : source)
                    changes->push_back({change.sequence, change.kind,
                        change.manualId, change.name, change.value});
                return true;
            },
            [playtests](std::vector<playtest::SwitchIdentity> *inventory,
                        std::wstring *failure) {
                if (!playtests->owner->advancedSession) return false;
                std::vector<advanced_session::SwitchInventoryEntry> source;
                if (!playtests->owner->advancedSession->switchInventory(
                        &source, failure)) return false;
                inventory->clear();
                for (const auto &entry : source)
                    inventory->push_back({entry.manualId, entry.name});
                return true;
            }});
    WNDCLASSEXW cls{};
    cls.cbSize = sizeof(cls);
    cls.lpfnWndProc = procedure;
    cls.hInstance = instance;
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
    cls.hIconSm = cls.hIcon;
    cls.hbrBackground = nullptr;
    cls.lpszClassName = kClassName;
    if (!RegisterClassExW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        if (error) *error = L"Cannot register Kiki workspace windows: " +
                            windowsError(GetLastError());
        return false;
    }
    WNDCLASSEXW gridClass{};
    gridClass.cbSize = sizeof(gridClass);
    gridClass.lpfnWndProc = switchGridProcedure;
    gridClass.hInstance = instance;
    gridClass.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    gridClass.hbrBackground = nullptr;
    gridClass.lpszClassName = kSwitchGridClassName;
    if (!RegisterClassExW(&gridClass) &&
        GetLastError() != ERROR_CLASS_ALREADY_EXISTS) {
        if (error) *error = L"Cannot register Kiki switch layout: " +
                            windowsError(GetLastError());
        return false;
    }
    if (!impl_->guestSystem.initialize(
            instance, impl_->advancedSession.get(), paths, settings, error))
        return false;
    if (!impl_->insiderConnected.initialize(
            instance, impl_->advancedSession.get(), paths, settings,
            launchSettings, selectedGameStatePath, selectedGameProfileId,
            error))
        return false;
    if (!impl_->ledReplay.initialize(
            instance, paths, settings, launchSettings, runtime, error))
        return false;
    impl_->switchHistory.initialize(instance, paths, settings, impl_->advancedSession.get(),
        [this](const std::wstring &path) {
            if (std::filesystem::path(path).parent_path() !=
                std::filesystem::path(playtest::directory(impl_->tableDirectory))) return;
            impl_->show(Kind::Playtests);
            auto *context = impl_->context(Kind::Playtests);
            reloadPlaytests(context);
            for (std::size_t index = 0; index < context->scenarios.size(); ++index)
                if (context->scenarios[index].source == path) {
                    SendMessageW(GetDlgItem(context->window, IdPlaytestScenario), CB_SETCURSEL, index, 0);
                    SendMessageW(context->window, WM_COMMAND,
                        MAKEWPARAM(IdPlaytestScenario, CBN_SELCHANGE), 0);
                    break;
                }
        });
    if (!impl_->liveLog.initialize(instance, paths, settings,
                                    error))
        return false;
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::workspace
