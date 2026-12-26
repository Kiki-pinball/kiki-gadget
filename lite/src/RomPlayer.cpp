#include "RomPlayer.h"
#include "RomTools.h"
#include "PlayerControls.h"
#include "PlayerStartup.h"
#include "Preferences.h"
#include "Staging.h"
#include "Widgets.h"
#ifdef _WIN32
#include "modules/workspace/presentation/RomFramePainting.h"
#include "modules/workspace/presentation/StartupBannerPainting.h"
#include <commctrl.h>
#include "Insider.h"
#include "modules/diagnostics/ic_monitor/InsiderConnectedWindow.h"
#include "modules/diagnostics/ic_player/PlayerScan.h"
#include "modules/diagnostics/ic_player/ScannerPort.h"
#include "modules/runtime/sessions/advanced/AdvancedSession.h"
#else
#include <FL/Fl_Gl_Window.H>
#include <FL/gl.h>
#endif
#include <FL/Fl.H>
#include <FL/Fl_Double_Window.H>
#include <FL/fl_draw.H>
#include <FL/platform.H>
#include <algorithm>

namespace kiki::lite::ui {
using namespace native;
namespace {
#ifdef _WIN32
using DisplayBase = Fl_Widget;
std::wstring activateEvent(DWORD pid) { return L"Local\\KikiLiteActivate-" + std::to_wstring(pid); }
std::wstring monitorEvent(DWORD pid) { return L"Local\\KikiLiteMonitor-" + std::to_wstring(pid); }
std::wstring loginEvent(DWORD pid) { return L"Local\\KikiLiteLogin-" + std::to_wstring(pid); }
#else
using DisplayBase = Fl_Gl_Window;
using RuntimeHost = DesktopSession;
#endif

class Display : public DisplayBase {
    RuntimeHost &runtime_;
    bool secondary_;
public:
    RomTools *tools = nullptr;
    startup::Banner banner = startup::Banner::Hidden;
#ifndef _WIN32
    GLuint texture_ = 0;
    unsigned tw_ = 0, th_ = 0;
    uint64_t sequence_ = 0;
#endif
    explicit Display(RuntimeHost &runtime, bool secondary=false)
        : DisplayBase(0,0,960,540), runtime_(runtime), secondary_(secondary) {
#ifndef _WIN32
        mode(FL_RGB | FL_DOUBLE);
        end();
#endif
    }
    void draw() override {
        const auto frame = secondary_ ? runtime_.secondaryDisplaySnapshot() :
                           tools ? runtime_.displaySnapshot() : nullptr;
        const bool ready = frame && !frame->bgra.empty();
#ifdef _WIN32
        fl_color(FL_BLACK);
        fl_rectf(x(),y(),w(),h());
        const auto scale = Fl::screen_scale(window()->screen_num());
        RECT area{0,0,LONG(w()*scale),LONG(h()*scale)};
        if (ready) {
            workspace::paintRomFrame(fl_win32_gc(),area,frame->bgra.data(),frame->width,frame->height);
            if (!secondary_) {
                runtime_.noteDisplayPainted(frame->sequence);
            }
        }
        if (secondary_) return;
        if constexpr (KIKI_LITE_STARTUP_BANNERS) {
            if (!ready) workspace::paintLoadingBanner(fl_win32_gc(),area);
            else workspace::paintStartupBanner(fl_win32_gc(),area,banner);
        }
#else
        if (!context_valid()) {
            glGenTextures(1,&texture_);
            glBindTexture(GL_TEXTURE_2D,texture_);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            tw_ = th_ = 0;
            sequence_ = 0;
            std::fprintf(stderr,"%s OpenGL: %s\n",strings::testRom,glGetString(GL_RENDERER));
        }
        glClearColor(0,0,0,1);
        glClear(GL_COLOR_BUFFER_BIT);
        if (ready) {
            const auto scale = std::min(double(pixel_w())/frame->width,double(pixel_h())/frame->height);
            const int width = int(frame->width*scale), height = int(frame->height*scale);
            glViewport((pixel_w()-width)/2,(pixel_h()-height)/2,width,height);
            glMatrixMode(GL_PROJECTION);
            glLoadIdentity();
            glMatrixMode(GL_MODELVIEW);
            glLoadIdentity();
            glEnable(GL_TEXTURE_2D);
            glBindTexture(GL_TEXTURE_2D,texture_);
            if (tw_ != frame->width || th_ != frame->height) {
                tw_ = frame->width;
                th_ = frame->height;
                glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA,tw_,th_,0,GL_BGRA,GL_UNSIGNED_BYTE,nullptr);
            }
            if (sequence_ != frame->sequence) {
                glTexSubImage2D(GL_TEXTURE_2D,0,0,0,tw_,th_,GL_BGRA,GL_UNSIGNED_BYTE,frame->bgra.data());
                sequence_ = frame->sequence;
            }
            glColor3f(1,1,1);
            glBegin(GL_QUADS);
            glTexCoord2f(0,0); glVertex2f(-1, 1);
            glTexCoord2f(1,0); glVertex2f( 1, 1);
            glTexCoord2f(1,1); glVertex2f( 1,-1);
            glTexCoord2f(0,1); glVertex2f(-1,-1);
            glEnd();
            glDisable(GL_TEXTURE_2D);
            if (!secondary_) runtime_.noteDisplayPainted();
        }
        if (secondary_) return;
        if constexpr (KIKI_LITE_STARTUP_BANNERS) {
            const auto label = ready ? utf8(startup::text(banner)) : std::string(strings::loadingRom);
            if (!label.empty()) {
                draw_begin();
                const int top = ready ? h()-52 : (h()-44)/2;
                fl_color(FL_BLACK);
                fl_rectf((w()-368)/2,top,368,44);
                fl_color(amber);
                fl_rectf((w()-368)/2,top,368,3);
                fl_font(FL_COURIER_BOLD,22);
                fl_draw(label.c_str(),0,top,w(),44,FL_ALIGN_CENTER);
                draw_end();
            }
        }
#endif
        if (!tools || !tools->fps) return;
        const auto rates = runtime_.displayRates();
        const auto rate = [](double value,bool available) {
            if (!available) return std::string(strings::fpsUnavailable);
            char buffer[32];
            snprintf(buffer,sizeof buffer,"%.1f",value);
            return std::string(buffer);
        };
        const auto first = strings::srcFps + rate(rates.sourceFps,rates.sourceAvailable) +
                           strings::hostFps + rate(rates.hostFps,rates.hostAvailable);
        const auto second = strings::renderFps + rate(rates.renderFps,rates.renderAvailable) +
                            strings::drawFps + rate(rates.drawFps,rates.drawAvailable);
#ifndef _WIN32
        draw_begin();
#endif
        fl_color(well);
        fl_rectf(12,12,278,52);
        fl_color(ink);
        fl_font(FL_COURIER_BOLD,14);
        fl_draw(first.c_str(),24,33);
        fl_draw(second.c_str(),24,54);
#ifndef _WIN32
        draw_end();
#endif
    }
};

class Player final : public Fl_Double_Window {
    RuntimeHost &runtime_;
    Display *display_;
    PlayerControls controls_;
    std::unique_ptr<Fl_Double_Window> second_;
    bool wantSecond_ = true;
    uint64_t secondSequence_ = 0;
    void syncSecondScreen() {
        const auto frame = runtime_.secondaryDisplaySnapshot();
        const bool available = frame && frame->width && frame->height && !frame->bgra.empty();
        if (!available || !wantSecond_) {
            if (second_ && second_->shown()) second_->hide();
            controls_.secondScreen(available,false);
            return;
        }
        if (!second_) {
            // A separate top-level window, even if a tool is being created.
            auto *group = Fl_Group::current();
            Fl_Group::current(nullptr);
            int sx,sy,sw,sh;
            Fl::screen_work_area(sx,sy,sw,sh,screen_num());
            const double scale = std::min(std::min(520,sw/2)/double(frame->width),
                                          (sh/2)/double(frame->height));
            const int width = std::max(1,int(frame->width*scale));
            const int height = std::max(1,int(frame->height*scale));
            const int left = x()+w()+width+24 <= sx+sw ? x()+w()+12 :
                             x()-width-12 >= sx ? x()-width-12 : sx+sw-width-12;
            second_ = std::make_unique<Fl_Double_Window>(left,std::clamp(y(),sy+32,sy+sh-height),
                                                        width,height,strings::secondScreen);
            auto *panel = new Display(runtime_,true);
            panel->resize(0,0,width,height);
            second_->resizable(panel);
            second_->end();
            Fl_Group::current(group);
            second_->callback([](Fl_Widget *,void *p) {
                auto &player = *static_cast<Player *>(p);
                player.wantSecond_ = false;
                player.syncSecondScreen();
            },this);
        }
        if (!second_->shown()) showWindow(*second_);
        if (secondSequence_ != frame->sequence) second_->child(0)->redraw();
        secondSequence_ = frame->sequence;
        controls_.secondScreen(true,true);
    }
    unsigned ticks_ = 0;
#ifdef _WIN32
    HANDLE login_ = nullptr, monitorEvent_ = nullptr, activate_ = nullptr;
    advanced_session::Session session_{&runtime_,nullptr};
    PortablePaths monitorPaths_;
    insider_connected::Monitor monitor_;
    ic::ScannerPort scanner_;
    std::wstring state_;
    void applyPlayer(const std::string &scan = {}, bool login = true) {
        Insider settings;
        std::wstring error;
        if (!settings.load(preferenceFile(),error)) { showAlert(utf8(error)); return; }
        const auto *player = scan.empty() ? settings.store.activePlayer() : ic::findPlayerForScan(settings.store,scan);
        if (!settings.enabled || !player) return;
        const auto id = ic::identityOf(*player);
        if (!detail::writeInsiderPlayerProfile(state_,id.uuid,id.name,id.avatar,id.color,&error) ||
            !(login ? session_.logInPlayer(id.uuid,id.name,id.loginCode,&error,id.avatar,id.color)
                    : session_.setPlayerIdentity(id.uuid,id.name,&error,id.avatar,id.color)))
            showAlert(utf8(error));
    }
    int handle(int event) override {
        if (login_ && event==FL_SHORTCUT && Fl::event_key()==FL_F+8) { applyPlayer(); return 1; }
        return Fl_Double_Window::handle(event);
    }
#endif
    static void tick(void *data) {
        auto &self = *static_cast<Player *>(data);
        if (!self.shown()) return;
        if (playerStopRequested()) { self.hide(); return; }
        self.controls_.releaseDue();
#ifdef _WIN32
        if (self.monitorEvent_ && WaitForSingleObject(self.monitorEvent_,0)==WAIT_OBJECT_0)
            self.monitor_.show();
        if (self.activate_ && WaitForSingleObject(self.activate_,0)==WAIT_OBJECT_0) self.applyPlayer({},false);
        if (self.login_ && WaitForSingleObject(self.login_,0)==WAIT_OBJECT_0) self.applyPlayer();
        if (self.scanner_.isOpen() && self.ticks_%4==0) {
            std::vector<std::string> scans;
            std::wstring error;
            if (!self.scanner_.poll(&scans,&error)) showAlert(utf8(error));
            for (const auto &scan : scans) if (!scan.empty()) self.applyPlayer(scan);
        }
#endif
        bool repaint = self.runtime_.pollPrimaryDisplay();
        self.syncSecondScreen();
        if constexpr (KIKI_LITE_STARTUP_BANNERS) {
            const auto next = self.runtime_.startupBanner();
            repaint |= self.display_->banner != next;
            self.display_->banner = next;
        }
        if (repaint || self.ticks_ % 30 == 0) self.display_->redraw();
        if (!(self.ticks_++ % 2)) {
            self.runtime_.serviceOutputChanges();
            self.display_->tools->refresh();
        }
        if (!self.runtime_.running()) {
            bool failed = false;
            const auto message = self.runtime_.stateText(&failed);
            if (failed) showAlert(utf8(message));
            self.hide();
            return;
        }
        if (self.shown()) Fl::repeat_timeout(1.0/60,tick,data);
    }
public:
    Player(RuntimeHost &runtime, const Table &game)
        : Fl_Double_Window(960,644), runtime_(runtime), display_(new Display(runtime)),
          controls_([this](const std::wstring &id,bool down) {
#ifdef _WIN32
              return runtime_.setSwitch(id,down,nullptr);
#else
              return runtime_.setSwitch(utf8(id),down);
#endif
          },[this](unsigned index) { display_->tools->show(index); },
          [this] { wantSecond_ = !wantSecond_; syncSecondScreen(); }) {
        const auto name = game.vpx.empty() ? game.gameId() : utf8(io::name(game.folder.filename()));
        copy_label((std::string(strings::testRom)+strings::testRomSeparator+name).c_str());
        color(paper);
        resizable(display_);
        size_range(820,420);
        end();
    }
    ~Player() override {
        Fl::remove_timeout(tick,this);
#ifdef _WIN32
        if (login_) CloseHandle(login_);
        if (activate_) CloseHandle(activate_);
        if (monitorEvent_) CloseHandle(monitorEvent_);
#endif
    }
#ifdef _WIN32
    void enableLogin(const Insider &ic,const std::wstring &state,const PortablePaths &paths) {
        if (!ic.enabled) return;
        state_ = state;
        activate_ = CreateEventW(nullptr,FALSE,FALSE,activateEvent(GetCurrentProcessId()).c_str());
        login_ = CreateEventW(nullptr,FALSE,FALSE,loginEvent(GetCurrentProcessId()).c_str());
        std::wstring error;
        monitorPaths_=paths;
        monitorPaths_.logDirectory=joinPath(state,L"local_ic");
        if (monitor_.initialize(GetModuleHandleW(nullptr),&session_,&monitorPaths_,nullptr,&error))
            monitorEvent_=CreateEventW(nullptr,FALSE,FALSE,monitorEvent(GetCurrentProcessId()).c_str());
        if (!ic.scanner.empty() && !scanner_.open(wide(ic.scanner),9600,&error))
            showAlert(utf8(error));
    }
#endif
    bool load(const std::function<bool(const std::atomic_bool &)> &start) {
#ifdef __linux__
        // Give WSLg a distinct taskbar group and avoid stacking the player
        // over the wizard at Xwayland's default origin.
        xclass("KikiTestROM");
        int x, y, width, height;
        Fl::screen_work_area(x,y,width,height);
        position(x+std::max(0,(width-w())/2),y+std::max(0,(height-h())/2));
#endif
        showWindow(*this);
        // display_ and controls_ are bound only by play(), after startup.
        return runPlayerStartup(start,[this] {
            if (shown() && !playerStopRequested()) return false;
            if (shown()) hide();
            return true;
        },[](bool closing) {
            if (closing) Fl::check();
            else Fl::wait(.016);
        });
    }
    int play(RomTools &tools) {
        display_->tools = &tools;
#ifdef _WIN32
        std::vector<RuntimeSwitchState> rows;
        runtime_.switchStates(&rows);
        std::vector<quick_switch::Candidate> candidates;
        for (const auto &row : rows) candidates.push_back({row.manualId,row.name});
        controls_.bind(candidates);
#else
        controls_.bind(tools.switches());
#endif
        Fl::add_timeout(0,tick,this);
        while (shown() && Fl::wait()) {}
        return 0;
    }
};
} // namespace

// Run ROM gets its own event loop and runtime environment. A runtime failure
// cannot take the setup wizard or an in-progress card import down with it.
#ifdef _WIN32
namespace {
HANDLE stopEvent(DWORD pid) {
    const auto name = L"Local\\KikiLiteStop-" + std::to_wstring(pid);
    return CreateEventW(nullptr,TRUE,FALSE,name.c_str());
}
}

bool playerStopRequested() {
    static const HANDLE stop = stopEvent(GetCurrentProcessId());
    return stop && WaitForSingleObject(stop,0) == WAIT_OBJECT_0;
}

PlayerProcess::~PlayerProcess() {
    if (process_) CloseHandle(process_);
    if (event_) CloseHandle(event_);
}

bool PlayerProcess::running() {
    return process_ && WaitForSingleObject(process_,0) == WAIT_TIMEOUT;
}

bool PlayerProcess::signalIc(IcCommand command) {
    if (!running() || stopping_) return false;
    const auto pid=GetProcessId(process_);
    const auto name=command==IcCommand::Monitor?monitorEvent(pid):
                    command==IcCommand::Login?loginEvent(pid):activateEvent(pid);
    HANDLE event = OpenEventW(EVENT_MODIFY_STATE,FALSE,name.c_str());
    if (!event) return false;
    const bool sent = SetEvent(event);
    CloseHandle(event);
    return sent;
}

bool PlayerProcess::stop() {
    if (!running()) return true;
    if (!event_) event_ = stopEvent(GetProcessId(process_));
    stopping_ = event_ && SetEvent(event_);
    return stopping_;
}

bool PlayerProcess::start(const Table &game) {
    if (process_) return false;
    const auto app = executablePath().wstring();
    if (app.empty() || game.rom.wstring().find(L'"') != std::wstring::npos) return false;
    auto command = L"\"" + app + L"\" --test-rom \"" + game.rom.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(app.c_str(),command.data(),nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&process))
        return false;
    CloseHandle(process.hThread);
    process_ = process.hProcess;
    return true;
}

#endif

int runPlayer(const fs::path &rom) {
    if (playerStopRequested()) return 0;
    const auto failure = [](const std::wstring &message) {
        showAlert(utf8(message));
        return 1;
    };
    const auto file = preferenceFile();
    Installation host;
    if (!loadSelection(file,host) || !host.hasKiki) return failure(strings::noRuntime);
    const auto games = savedGames(file);
    const auto game = std::find_if(games.begin(),games.end(),[&](const auto &entry){return entry.rom==rom;});
    if (game == games.end()) return failure(strings::invalidRom);
    LaunchSettings launch;
    if (!prepareTest(*game,host.plugins,launch)) return failure(strings::invalidRom);
    std::wstring error;
#ifdef _WIN32
    Staging work;
    if (!work.begin(fs::temp_directory_path(),error)) return failure(error);
    PortablePaths paths;
    paths.executable = io::name(executablePath());
    paths.applicationDirectory = io::name(file.parent_path());
    paths.dataRoot = io::name(work.path());
    paths.configDirectory = io::name(work.path()/"config");
    paths.cacheDirectory = io::name(work.path()/"cache");
    paths.logDirectory = io::name(work.path()/"logs");
    InitCommonControls();
    const auto initialized = CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED);
    struct Com { HRESULT result; ~Com() { if (SUCCEEDED(result)) CoUninitialize(); } } com{initialized};
    SessionLog log;
    Insider insider;
    if (!insider.load(file,error)) return failure(error);
    launch.showStartupMessages = KIKI_LITE_STARTUP_BANNERS;
#else
    if (!Fl_Gl_Window::can_do(FL_RGB | FL_DOUBLE)) {
        showAlert(strings::noGraphics);
        return 1;
    }
#endif
    RuntimeHost runtime;
    Player player(runtime,*game);
    const auto start = [&](const std::atomic_bool &cancel) {
#ifdef _WIN32
        (void)cancel;
        const auto result = CoInitializeEx(nullptr,COINIT_MULTITHREADED);
        ic::Identity identity;
        const bool ok = insider.prepare(launch,host.tables/"kiki",identity,error) &&
            runtime.start(paths,launch,&log,&error,identity.uuid,identity.name,identity.avatar,identity.color);
        if (SUCCEEDED(result)) CoUninitialize();
        return ok;
#else
        return runtime.start(launch,error,&cancel);
#endif
    };
    bool loaded = false;
    try {
        loaded = player.load(start);
    } catch (const std::exception &) {
        error = strings::runtimeFailed;
    }
    if (!player.shown() || playerStopRequested()) return 0;
    if (!loaded) { player.hide(); return failure(error); }
#ifdef _WIN32
    player.enableLogin(insider,launch.statePath,paths);
    RomTools tools(runtime,paths,launch,io::name(game->folder));
#else
    if (!runtime.audioActive()) showAlert(strings::noAudio);
    RomTools tools(runtime);
#endif
    return player.play(tools);
}
} // namespace kiki::lite::ui
