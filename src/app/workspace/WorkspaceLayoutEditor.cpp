#include "WorkspaceWindowOperations.h"
#include "WorkspaceBrowserDiagnostics.h"
#include "modules/workspace/tooling/FirmwareArtworkProvider.h"
#include "modules/workspace/tooling/LayoutEditorServer.h"
#include "modules/workspace/tooling/LayoutViewActions.h"
#include "modules/workspace/tooling/PlayfieldBundleResources.h"
#include "modules/workspace/tooling/PlayfieldBundleLayouts.h"
#include "modules/workspace/tooling/PlayfieldBundleStore.h"
#include "modules/workspace/shell/BrowserToolWindow.h"
#include "modules/workspace/presentation/PlayfieldToolsGroup.h"
#include "modules/workspace/presentation/ToolkitButtonPress.h"
#include "platform/windows/dialogs/Notice.h"
#include "core/AsyncSnapshot.h"

#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace kiki::native::workspace {
namespace {
namespace pb = kiki::native::playfield_bundles;
namespace les = kiki::native::layout_editor_server;

struct ToolView {
    std::string key;
    std::wstring model;
    bool followRuntime = false;
    ULONGLONG lastSnapshot = 0;
    BrowserDiagnostics diagnostics;
    struct EncodedFrame { std::string token, json; };
    kiki::AsyncSnapshot<EncodedFrame> encoding;
    std::unique_ptr<browser_tool::Window> window;
    // Created by the Playfield Tools button or its pop-out button, so that
    // button's toggle includes it. Dedicated Toolkit windows stay independent.
    bool ownedByPlayfieldTools = false;
};

// The windows have separate input tokens, observations and presentation workers.
// Their HTTP channels share one server, provider and layout store (and origin).
struct Host {
    std::unique_ptr<pb::FirmwareArtworkProvider> provider;
    std::unique_ptr<pb::Store> store;
    std::unique_ptr<les::Server> server;
    std::map<std::string, std::unique_ptr<ToolView>> views;
    Windows::Impl *owner = nullptr;
    bool closePending = false, closeApproved = false;
    bool dispatching = false, closeAfterDispatch = false;
    std::string checkingClose;
    std::set<std::string> confirmedClose;
    std::uint64_t closeSequence = 0;
};
std::unique_ptr<Host> g_host;

class DispatchGuard {
public:
    explicit DispatchGuard(Host &host) : host_(host) { host_.dispatching = true; }
    ~DispatchGuard() {
        host_.dispatching = false;
        if (host_.closeAfterDispatch) {
            host_.closeAfterDispatch = false;
            PostMessageW(host_.owner->mainWindow, WM_CLOSE, 0, 0);
        }
    }
private:
    Host &host_;
};

std::unique_ptr<pb::Provider> layoutProvider(const std::wstring &bundles, const std::wstring &root) {
    if (!bundles.empty())
        return std::make_unique<pb::OverlayProvider>(std::make_unique<pb::DirectoryProvider>(bundles), root);
    return std::make_unique<pb::OverlayProvider>(&pb::applicationProvider(), root);
}
std::wstring useLibrary(Windows::Impl *owner, pb::FirmwareArtworkProvider &provider) {
    // Resolve on the UI thread. HTTP workers only see the immutable paths.
    const auto sources = owner->playfieldSources ? owner->playfieldSources() : PlayfieldSources{};
    provider.setLibrary(sources.games, sources.model, owner->playfieldSettings.gamePath);
    return wide(sources.model);
}
std::wstring loadPlayfields(Host &host) {
    if (!host.store) {
        const LayoutSource source(*host.owner);
        const auto bundles = pb::developerBundleRoot(source.configured, source.application);
        host.provider = std::make_unique<pb::FirmwareArtworkProvider>(layoutProvider(bundles, source.overlays));
        host.store = bundles.empty()
            ? std::make_unique<pb::Store>(host.provider.get(), source.overlays)
            : std::make_unique<pb::Store>(host.provider.get(), bundles, source.overlays);
        host.server->attachStore(host.store.get());
    }
    return useLibrary(host.owner, *host.provider);
}
bool visible(const ToolView &view) {
    return view.window && view.window->handle() && IsWindowVisible(view.window->handle());
}
bool live(const ToolView &view) {
    return visible(view) && !IsIconic(view.window->handle()) && g_host->server->viewRequested(view.key);
}
std::wstring editorUrl(const ToolView &view) {
    return L"http://127.0.0.1:" + std::to_wstring(g_host->server->port()) +
        L"/?window=" + wide(view.key) + L"&view=" + wide(view.diagnostics.mode()) +
        (view.key == "tools" ? L"&popout=1" : L"&fixed=1") +
        (view.followRuntime ? L"&follow=1" : L"") +
        (view.model.empty() ? L"" : L"&game=" + view.model);
}
void closed(ToolView &view) {
    view.diagnostics.release(g_host->owner);
    g_host->server->resetView(view.key);
    if (view.diagnostics.mode() != "replay") return;
    for (const auto &[key, other] : g_host->views)
        if (key != view.key && visible(*other) && other->diagnostics.mode() == "replay") return;
    g_host->owner->ledReplay.close();
}
bool ensureHost(Context *context) {
    if (g_host) return true;
    auto host = std::make_unique<Host>();
    host->owner = context->owner;
    host->server = std::make_unique<les::Server>(nullptr, les::embeddedAssets(), pb::prepareDrawing);
    std::wstring error;
    if (!host->server->start(8733, &error)) {
        notice::show(context->window, error.c_str(), L"Playfield Tools", MB_OK | MB_ICONERROR);
        return false;
    }
    g_host = std::move(host);
    return true;
}
void showView(ToolView &view, bool preserve) {
    const auto *settings = g_host->owner->settings;
    if (!view.window->show(editorUrl(view), settings ? settings->launchpadPalette : L"purple",
                          settings && settings->toolkitAlwaysOnTop, preserve))
        notice::show(g_host->owner->mainWindow, L"Windows could not open this tool. Please try again.",
                     playfield_tools::windowTitle(view.key).c_str(), MB_OK | MB_ICONERROR);
}
ToolView *openView(Context *context, const std::string &key, const std::string &mode,
                   const std::wstring &requested, bool playfieldToolsOwned) {
    if (!context || !context->owner || !ensureHost(context) || g_host->closePending) return nullptr;
    const auto selected = layout_editor::playfieldView(mode) ? loadPlayfields(*g_host)
        : wide(pb::modelForProfile(context->owner->playfieldSettings.profileId));
    const auto &model = requested.empty() ? selected : requested;
    auto &view = g_host->views[key];
    if (!view) {
        view = std::make_unique<ToolView>();
        view->key = key;
        auto *target = view.get();
        view->window = std::make_unique<browser_tool::Window>(*context->owner->paths,
            [target] { if (g_host) closed(*target); },
            playfield_tools::windowTitle(key),
            key == "tools" ? L"LED Replay Browser" : L"Browser " + wide(key),
            static_cast<int>(g_host->views.size()) - 1);
        g_host->server->resetView(key);
    }
    // A window keeps its owner while it exists; reopening it or targeting it
    // from the pop-out button reassigns ownership.
    if (!view->window->handle() || playfieldToolsOwned)
        view->ownedByPlayfieldTools = playfieldToolsOwned;
    const bool follow = !playfieldToolsOwned && key != "editor" && key != "tools" && key != "replay";
    const bool preserve = view->window->handle() && view->model == model && view->followRuntime == follow;
    view->followRuntime = follow;
    view->model = model;
    view->diagnostics.view(context->owner,
        key == "tools" && preserve ? view->diagnostics.mode() : mode, utf8(model));
    showView(*view, preserve);
    return view.get();
}
// Check every editor, including hidden windows, before the application exits.
// A separately closed window counts as confirmed; stale callbacks cannot resume
// an earlier close sequence or dereference a destroyed host.
void confirmNextClose() {
    auto *host = g_host.get();
    if (!host || !host->closePending) return;
    for (const auto &[key, view] : host->views) {
        if ((key != "tools" && key != "editor") || !view->window->handle() || host->confirmedClose.count(key)) continue;
        host->checkingClose = key;
        const auto sequence = ++host->closeSequence;
        view->window->confirmClose([host, key, sequence](bool accepted) {
            if (g_host.get() != host || !host->closePending || sequence != host->closeSequence) return;
            host->checkingClose.clear();
            if (!accepted) { host->closePending = false; return; }
            host->confirmedClose.insert(key);
            confirmNextClose();
        });
        return;
    }
    host->checkingClose.clear();
    host->closePending = false;
    host->closeApproved = true;
    PostMessageW(host->owner->mainWindow, WM_CLOSE, 0, 0);
}
} // namespace

void openLayoutEditor(Context *context, const std::wstring &view) {
    const auto mode = view.empty() ? "editor" : utf8(view);
    if (context && layout_editor::diagnosticsView(mode))
        openView(context, view.empty() ? "tools" : mode, mode, {}, view.empty());
}
void toggleLayoutEditor(Context *context, const std::wstring &view) {
    if (!context || (g_host && (g_host->dispatching || g_host->closePending))) return;
    if (!view.empty()) {
        const auto key = utf8(view);
        if (g_host) {
            const auto found = g_host->views.find(key);
            if (found != g_host->views.end() && found->second->window->handle()) {
                const HWND handle = found->second->window->handle();
                switch (toolkit_button::press(1, visible(*found->second),
                                              context->owner->wasForeground(handle))) {
                case toolkit_button::Press::Hide: found->second->window->hide(); break;
                case toolkit_button::Press::BringToFront: bringToFront(handle); break;
                case toolkit_button::Press::Show:
                case toolkit_button::Press::ToggleGroup:
                    if (layout_editor::playfieldView(key)) loadPlayfields(*g_host);
                    showView(*found->second, true);
                    break;
                }
                return;
            }
        }
        openLayoutEditor(context, view);
        return;
    }
    std::vector<playfield_tools::GroupWindow> group;
    if (g_host) for (const auto &[key, window] : g_host->views)
        group.push_back({window->ownedByPlayfieldTools, window->window->handle() != nullptr, visible(*window),
                         context->owner->wasForeground(window->window->handle())});
    switch (playfield_tools::groupToggle(group)) {
    case playfield_tools::GroupToggle::HideOwned:
        for (const auto &[key, window] : g_host->views)
            if (window->ownedByPlayfieldTools && visible(*window)) window->window->hide();
        return;
    case playfield_tools::GroupToggle::RaiseOwned:
        for (const auto &[key, window] : g_host->views)
            if (window->ownedByPlayfieldTools && visible(*window)) bringToFront(window->window->handle());
        return;
    case playfield_tools::GroupToggle::ShowOwned: {
        loadPlayfields(*g_host);
        HWND front = nullptr;
        for (const auto &[key, window] : g_host->views) {
            if (!window->ownedByPlayfieldTools || !window->window->handle()) continue;
            showView(*window, true);
            if (!front || key == "tools") front = window->window->handle();
        }
        if (front) SetForegroundWindow(front);
        return;
    }
    case playfield_tools::GroupToggle::OpenPlayfield:
        openView(context, "tools", playfield_tools::kInitialView, {}, true);
        return;
    }
}

bool layoutViewsActive() {
    if (!g_host) return false;
    if (g_host->closePending) return true;
    for (const auto &[key, view] : g_host->views)
        if (g_host->server->viewRequested(key) || view->diagnostics.needsService() || view->encoding.busy()) return true;
    return false;
}
bool Windows::deferPlayfieldToolsClose() {
    if (!g_host) return false;
    if (g_host->dispatching) { g_host->closeAfterDispatch = true; return true; }
    if (g_host->closeApproved) { g_host->closeApproved = false; return false; }
    if (!g_host->closePending) {
        g_host->closePending = true;
        g_host->confirmedClose.clear();
        confirmNextClose();
    }
    return true;
}

void refreshLayoutLibrary(Windows::Impl *owner) {
    if (!g_host || g_host->owner != owner) return;
    for (const auto &[key, view] : g_host->views) {
        if (!visible(*view) || !layout_editor::playfieldView(view->diagnostics.mode())) continue;
        loadPlayfields(*g_host);
        return;
    }
}

void refreshLayoutViews(Windows::Impl *owner) {
    if (!g_host || !owner || g_host->dispatching) return;
    const DispatchGuard guard(*g_host);
    if (g_host->closePending && !g_host->checkingClose.empty() &&
        !g_host->views.at(g_host->checkingClose)->window->handle()) {
        g_host->confirmedClose.insert(g_host->checkingClose);
        confirmNextClose();
    }
    // std::map keeps existing windows stable if a pop-out inserts another view.
    for (const auto &[key, view] : g_host->views) {
        view->window->refresh(owner->settings ? owner->settings->launchpadPalette : L"purple");
        const bool active = live(*view);
        const auto actions = g_host->server->takeViewActions(key);
        auto phaseAt = owner->launchSettings && owner->launchSettings->debugLogs ? GetTickCount64() : 0;
        const auto phase = [&](const wchar_t *name) {
            if (!phaseAt) return;
            const auto now = GetTickCount64();
            if (now - phaseAt >= 50)
                owner->logLine(L"[playfield-tools] window=" + wide(key) + L" " + name + L"_ms=" + std::to_wstring(now - phaseAt));
            phaseAt = now;
        };
        if (active || !actions.empty()) view->diagnostics.synchronize(owner);
        view->diagnostics.service(owner, active);
        phase(L"sample");
        for (const auto &action : actions) {
            if (!visible(*view) || IsIconic(view->window->handle())) continue;
            const auto parts = layout_editor::viewActionParts(action);
            if (parts[0] == "window") {
                if (key == "tools" && layout_editor::validDiagnosticsAction(action)) {
                    const auto found = g_host->views.find(parts[1]);
                    if (found != g_host->views.end() && found->second->window->handle()) {
                        found->second->ownedByPlayfieldTools = true;
                        showView(*found->second, true);
                    } else {
                        openView(owner->context(Kind::Lights), parts[1], parts[1], wide(parts[2]), true);
                    }
                }
            } else {
                // Dedicated Toolkit windows keep their identity; only the main
                // Playfield Tools window can switch its dropdown to another tool.
                if (parts[0] == "view" && key != "tools" && parts[1] != key) continue;
                if (parts[0] == "view" && key == "tools" && !layout_editor::playfieldView(parts[1])) continue;
                if (!view->diagnostics.action(owner, view->window->handle(), action))
                    owner->ledReplay.browserAction(action, view->window->handle());
                view->model = wide(view->diagnostics.game());
            }
        }
        phase(L"actions");
        try {
            auto frame = view->encoding.take();
            if (frame && frame->token == view->diagnostics.token())
                g_host->server->publishViewState(std::move(frame->json), key);
        } catch (const std::exception &) {
            owner->logLine(L"[playfield-tools] Device presentation could not be prepared; retrying.");
        }
        phase(L"adopt");
        const auto now = GetTickCount64();
        if (!active || now - view->lastSnapshot < 50 || view->encoding.busy()) continue;
        view->lastSnapshot = now;
        auto input = view->diagnostics.snapshot();
        if (view->diagnostics.mode() == "replay") input.replay = owner->ledReplay.browserState();
        phase(L"capture");
        view->encoding.request([input = std::move(input)](const std::atomic<bool> &cancel) {
            return ToolView::EncodedFrame{input.token, cancel.load() ? std::string() : browser_diagnostics::encode(input)};
        });
    }
}

bool browserSwitchesActive() {
    if (g_host) for (const auto &[key, view] : g_host->views)
        if (view->diagnostics.mode() == "matrix" && live(*view)) return true;
    return false;
}
void releaseBrowserSwitches(Windows::Impl *owner, bool abandon) {
    if (g_host && g_host->owner == owner) for (const auto &[key, view] : g_host->views)
        view->diagnostics.release(owner, abandon);
}
void handleBrowserSwitchBinding(Windows::Impl *owner, const std::wstring &binding) {
    if (!g_host || g_host->owner != owner) return;
    // Prefer the focused window. A global binding must never be injected twice
    // merely because the same switch is visible in two windows.
    const auto foreground = GetForegroundWindow();
    for (const bool focused : {true, false}) for (const auto &[key, view] : g_host->views)
        if ((view->window->handle() == foreground) == focused && live(*view) &&
            view->diagnostics.mode() == "matrix" && view->diagnostics.binding(owner, binding)) return;
}
void stopLayoutEditor() {
    if (g_host) for (const auto &[key, view] : g_host->views) {
        view->diagnostics.release(g_host->owner);
        view->encoding.stop();
    }
    g_host.reset();
}
void Windows::shutdownPlayfieldTools() { stopLayoutEditor(); }

// Only copy paths here. Looking for developer bundles probes parent directories.
LayoutSource::LayoutSource(const Windows::Impl &owner) {
    if (owner.settings) configured = owner.settings->layoutEditorGadgetRoot;
    if (owner.paths) {
        application = owner.paths->applicationDirectory;
        overlays = (fs::path(owner.paths->dataRoot) / "playfield-layouts").wstring();
    }
}

std::unique_ptr<pb::Provider> LayoutSource::open() const {
    return layoutProvider(pb::developerBundleRoot(configured, application), overlays);
}

std::unique_ptr<pb::Provider> bundleProviderForViews(Context *context) {
    auto firmware = std::make_unique<pb::FirmwareArtworkProvider>(LayoutSource(*context->owner).open());
    useLibrary(context->owner, *firmware);
    return firmware;
}

}  // namespace kiki::native::workspace
