#include "RomPlayer.h"
#include "RomTools.h"
#include "PlayerControls.h"
#include "PlayerStartup.h"
#include "Preferences.h"
#include "Staging.h"
#include "Widgets.h"
#include <FL/Fl_Gl_Window.H>
#include <FL/gl.h>
#include <FL/Fl.H>
#include <FL/Fl_Double_Window.H>
#include <FL/fl_draw.H>
#include <FL/platform.H>
#include <algorithm>

namespace kiki::lite::ui {
using namespace native;
namespace {
using DisplayBase = Fl_Gl_Window;
using RuntimeHost = DesktopSession;

class Display : public DisplayBase {
    RuntimeHost &runtime_;
    bool secondary_;
public:
    RomTools *tools = nullptr;
    startup::Banner banner = startup::Banner::Hidden;
    GLuint texture_ = 0;
    unsigned tw_ = 0, th_ = 0;
    uint64_t sequence_ = 0;
    explicit Display(RuntimeHost &runtime, bool secondary=false)
        : DisplayBase(0,0,960,540), runtime_(runtime), secondary_(secondary) {
        mode(FL_RGB | FL_DOUBLE);
        end();
    }
    void draw() override {
        const auto frame = secondary_ ? runtime_.secondaryDisplaySnapshot() :
                           tools ? runtime_.displaySnapshot() : nullptr;
        const bool ready = frame && !frame->bgra.empty();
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
        draw_begin();
        fl_color(well);
        fl_rectf(12,12,278,52);
        fl_color(ink);
        fl_font(FL_COURIER_BOLD,14);
        fl_draw(first.c_str(),24,33);
        fl_draw(second.c_str(),24,54);
        draw_end();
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
    static void tick(void *data) {
        auto &self = *static_cast<Player *>(data);
        if (!self.shown()) return;
        if (playerStopRequested()) { self.hide(); return; }
        self.controls_.releaseDue();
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
              return runtime_.setSwitch(utf8(id),down);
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
    }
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
        controls_.bind(tools.switches());
        Fl::add_timeout(0,tick,this);
        while (shown() && Fl::wait()) {}
        return 0;
    }
};
} // namespace

// Run ROM gets its own event loop and runtime environment. A runtime failure
// cannot take the setup wizard or an in-progress card import down with it.

int runPlayer(const fs::path &rom) {
    if (playerStopRequested()) return 0;
    const auto failure = [](const std::wstring &message) {
        showAlert(utf8(message));
        return 1;
    };
    const auto file = preferenceFile();
    Installation host;
    loadSelection(file,host);
    const auto plugins = romPlugins(host);
    if (plugins.empty()) return failure(strings::noRuntime);
    const auto games = savedGames(file);
    const auto game = std::find_if(games.begin(),games.end(),[&](const auto &entry){return entry.rom==rom;});
    if (game == games.end()) return failure(strings::invalidRom);
    LaunchSettings launch;
    if (!prepareTest(*game,plugins,launch)) return failure(strings::invalidRom);
    std::wstring error;
    if (!Fl_Gl_Window::can_do(FL_RGB | FL_DOUBLE)) {
        showAlert(strings::noGraphics);
        return 1;
    }
    RuntimeHost runtime;
    Player player(runtime,*game);
    const auto start = [&](const std::atomic_bool &cancel) {
        return runtime.start(launch,error,&cancel);
    };
    bool loaded = false;
    try {
        loaded = player.load(start);
    } catch (const std::exception &) {
        error = strings::runtimeFailed;
    }
    if (!player.shown() || playerStopRequested()) return 0;
    if (!loaded) { player.hide(); return failure(error); }
    if (!runtime.audioActive()) showAlert(strings::noAudio);
    RomTools tools(runtime);
    return player.play(tools);
}
} // namespace kiki::lite::ui
