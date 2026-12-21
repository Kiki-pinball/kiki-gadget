#include "RomTools.h"
#include "ToolMenus.h"
#include "Strings.h"
#include "Widgets.h"
#include "app/workspace/WorkspaceBrowserDiagnostics.h"
#include "modules/diagnostics/performance/WorkerClient.h"
#include "modules/workspace/tooling/LayoutViewActions.h"
#include "modules/workspace/tooling/PlayfieldBundleResources.h"
#include "platform/windows/BrowserView.h"
#include "platform/windows/InputMonitor.h"
#include "core/AsyncSnapshot.h"
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Box.H>
#include <FL/platform.H>
#include <commctrl.h>
#include <array>

namespace kiki::lite::ui {
using namespace native;
namespace {
constexpr const char *names[] = {strings::switches,strings::playfield,strings::performance,strings::devices};
constexpr const char *keys[] = {"matrix","tools","performance","devices"};
constexpr unsigned matrix = 0, playfield = 1, metrics = 2;

} // namespace

bool liteAssets(const std::string &path, std::string *data, std::string *mime) {
    if (!layout_editor_server::embeddedAssets()(path,data,mime)) return false;
    return path != "editor.html" || liteMenus(data);
}

namespace {
struct Pane final : Fl_Double_Window {
    browser_view::View browser;
    workspace::BrowserDiagnostics diagnostics;
    struct Output { std::string token, json; };
    AsyncSnapshot<Output> encoder;
    Fl_Widget *status;
    Fl_Button *pin, *fps = nullptr;
    bool pinned = false;
    ULONGLONG last = 0;

    Pane(unsigned index, bool &overlay) : Fl_Double_Window(1120,740,names[index]) {
        color(paper);
        text(16,8,230,38,names[index],18,ink,true);
        pin = button(w()-100,8,84,strings::pin,[this] {
            pinned = !pinned;
            SetWindowPos(fl_xid(this),pinned ? HWND_TOPMOST : HWND_NOTOPMOST,0,0,0,0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
            pin->copy_label(pinned ? strings::unpin : strings::pin);
        });
        if (index == metrics)
            fps = button(w()-211,8,100,overlay ? strings::fpsOn : strings::fpsOff,[this,&overlay] {
                overlay = !overlay;
                fps->copy_label(overlay ? strings::fpsOn : strings::fpsOff);
            });
        // Keep both right-hand controls anchored when the browser grows.
        resizable(new Fl_Box(255,56,410,h()-56));
        status = text(20,82,650,86,strings::openingTool,15,muted,false,true);
        size_range(720,440);
        end();
    }
    ~Pane() override { browser.close(); }
    void bounds() {
        if (!shown()) return;
        auto hwnd = fl_xid(this);
        RECT rect{};
        GetClientRect(hwnd,&rect);
        rect.top = MulDiv(56,rect.bottom,h());
        browser.resize(rect,GetDpiForWindow(hwnd));
        browser.moved();
    }
    void resize(int x,int y,int w,int h) override {
        Fl_Double_Window::resize(x,y,w,h);
        bounds();
    }
    void open(const PortablePaths &paths,const std::wstring &url) {
        browser.open(fl_xid(this),paths.dataRoot,url,[this](const std::wstring &message) {
            status->copy_label(utf8(message).c_str());
        });
        bounds();
        browser.visible(true);
    }
};
} // namespace

struct RomTools::Impl {
    const PortablePaths &paths;
    workspace::DiagnosticsHost host;
    playfield_bundles::Store store{&playfield_bundles::embeddedProvider(),L""};
    layout_editor_server::Server server{&store,liteAssets,playfield_bundles::prepareDrawing};
    std::unique_ptr<performance::WorkerClient> worker;
    std::array<std::unique_ptr<Pane>,4> panes;
    std::string model;
    bindings::InputMonitor input;
    bool dispatching = false;

    Impl(RuntimeHost &runtime,const PortablePaths &where,const LaunchSettings &launch,const std::wstring &folder)
        : paths(where),model(utf8(launch.profileId.substr(0,launch.profileId.find('/')))) {
        host.scope = launch.profileId;
        host.tableDirectory = folder;
        host.playfieldSettings = launch;
        host.advancedSession = std::make_unique<advanced_session::Session>(&runtime,nullptr);
        host.switchHistory.initialize(GetModuleHandleW(nullptr),&paths,nullptr,host.advancedSession.get(),{});
        host.switchHistory.setGame(folder,launch.profileId);
    }
    ~Impl() {
        for (unsigned i=0;i<panes.size();++i) close(i);
        host.switchHistory.close();
        server.stop();
    }
    static LRESULT CALLBACK onInput(HWND hwnd, UINT msg, WPARAM w, LPARAM l, UINT_PTR, DWORD_PTR data) {
        auto &self = *reinterpret_cast<Impl *>(data);
        if (msg == WM_INPUT && self.panes[matrix]) {
            DWORD process = 0;
            GetWindowThreadProcessId(GetForegroundWindow(),&process);
            if (process == GetCurrentProcessId()) {
                if (auto key = self.input.read(reinterpret_cast<HRAWINPUT>(l))) {
                    if (bindings::capturing()) bindings::captureConsumer(*key);
                    else self.panes[matrix]->diagnostics.binding(&self.host,bindings::encode(*key));
                }
            }
        }
        return DefSubclassProc(hwnd,msg,w,l);
    }
    void close(unsigned index) {
        auto &pane = panes[index];
        if (!pane) return;
        if (index == matrix) {
            input.stop();
            if (pane->shown()) RemoveWindowSubclass(fl_xid(pane.get()),onInput,1);
        }
        pane->diagnostics.release(&host);
        pane.reset();
        if (index == metrics) worker.reset();
        else server.resetView(keys[index]);
    }
    void show(unsigned index,bool &fps) {
        auto &pane = panes.at(index);
        if (pane && pane->shown()) { pane->show(); return; }
        close(index);
        pane = std::make_unique<Pane>(index,fps);
        pane->show();
        if (index == metrics) {
            worker = std::make_unique<performance::WorkerClient>();
            worker->paths = paths;
            if (!worker->start()) pane->status->copy_label(strings::toolError);
            return;
        }
        if (index == playfield) {
            auto models = playfield_bundles::embeddedProvider().models();
            if (std::find(models.begin(),models.end(),model) == models.end()) {
                pane->status->copy_label(strings::missingLayout);
                return;
            }
        }
        std::wstring error;
        if (!server.running() && !server.start(0,&error)) {
            pane->status->copy_label(utf8(error).c_str());
            return;
        }
        const std::string key = keys[index];
        const std::string mode = index == playfield ? "lights" : key;
        server.resetView(key);
        pane->diagnostics.view(&host,mode,model);
        const auto url = L"http://127.0.0.1:" + std::to_wstring(server.port()) +
            L"/?lite=1&window=" + wide(key) + L"&view=" + wide(mode) +
            (index == playfield ? L"" : L"&fixed=1") + L"&game=" + wide(model);
        pane->open(paths,url);
        if (index == matrix) {
            const HWND hwnd = fl_xid(pane.get());
            SetWindowSubclass(hwnd,onInput,1,reinterpret_cast<DWORD_PTR>(this));
            input.start(hwnd);
        }
    }
    void refresh(unsigned index,Pane &pane) {
        if (index == metrics) {
            if (!worker || !worker->process) return;
            if (WaitForSingleObject(worker->process,0) != WAIT_TIMEOUT) {
                pane.status->copy_label(strings::toolError);
                worker.reset();
            } else if (!worker->ready) {
                const auto url = worker->url();
                if (!url.empty()) { pane.open(paths,url); worker->ready = true; }
                else if (GetTickCount64()-worker->started > 10000) {
                    pane.status->copy_label(strings::toolError);
                    worker.reset();
                }
            }
            return;
        }
        const std::string key = keys[index];
        const bool active = !IsIconic(fl_xid(&pane)) && server.viewRequested(key);
        auto &d = pane.diagnostics;
        if (active) d.synchronize(&host);
        d.service(&host,active);
        for (const auto &action : server.takeViewActions(key)) {
            if (!active || !layout_editor::validDiagnosticsAction(action)) continue;
            const auto parts = layout_editor::viewActionParts(action);
            if (parts[0]=="view") {
                if (parts[2]!=model) continue;
                if (index == playfield ? (parts[1]!="lights" && parts[1]!="switches" && parts[1]!="mechanisms")
                                       : parts[1]!=key) continue;
            }
            d.action(&host,fl_xid(&pane),action);
        }
        if (!active) return;
        if (auto output = pane.encoder.take(); output && output->token == d.token())
            server.publishViewState(std::move(output->json),key);
        const auto now = GetTickCount64();
        if (now-pane.last < 75 || pane.encoder.busy()) return;
        pane.last = now;
        pane.encoder.request([frame=d.snapshot()](const std::atomic<bool> &) {
            return Pane::Output{frame.token,browser_diagnostics::encode(frame)};
        });
    }
};

RomTools::RomTools(RuntimeHost &runtime,const PortablePaths &paths,const LaunchSettings &launch,
                   const std::wstring &folder) : impl_(std::make_unique<Impl>(runtime,paths,launch,folder)) {}
RomTools::~RomTools() = default;
void RomTools::show(unsigned index) { impl_->show(index,fps); }
void RomTools::refresh() {
    if (impl_->dispatching) return;
    impl_->dispatching = true;
    impl_->host.switchHistory.refresh();
    for (unsigned i=0;i<impl_->panes.size();++i) {
        auto &pane = impl_->panes[i];
        if (!pane) continue;
        if (!pane->shown()) impl_->close(i);
        else impl_->refresh(i,*pane);
    }
    impl_->dispatching = false;
}
} // namespace kiki::lite::ui
