#pragma once
#include "Strings.h"
#include "Widgets.h"
#include "modules/launchpad/controls/QuickSwitch.h"
#include <FL/fl_draw.H>
#include <algorithm>
#include <array>
#include <chrono>

namespace kiki::lite::ui {
// The player owns the controls and ticks releases on the UI thread. Closing
// the player also releases any outstanding tap before the runtime stops.
class PlayerControls final : public Fl_Group {
    using Key = native::quick_switch::Action;
    using Clock = std::chrono::steady_clock;
    struct Control {
        Key key;
        const char *label;
        Symbol icon;
        int width;
    };
    static constexpr Control controls[] = {
        {Key::ServiceBack, strings::serviceBack, Symbol::Blank, 66},
        {Key::ServiceMinus, strings::serviceMinus, Symbol::Blank, 82},
        {Key::ServicePlus, strings::servicePlus, Symbol::Blank, 82},
        {Key::ServiceSelect, strings::serviceSelect, Symbol::Blank, 66},
        {Key::LeftFlipper, strings::leftFlipper, Symbol::LeftBat, 126},
        {Key::ActionButton, strings::actionButton, Symbol::ActionKey, 100},
        {Key::RightFlipper, strings::rightFlipper, Symbol::RightBat, 126},
        {Key::Coin, strings::coin, Symbol::Coin, 92},
        {Key::Start, strings::startSwitch, Symbol::Play, 108},
    };
    struct Tap {
        Fl_Button *button = nullptr;
        std::wstring id;
        Clock::time_point release{};
    };
    using Send = std::function<bool(const std::wstring &,bool)>;
    Send send_;
    std::array<Fl_Button *,4> views_{};
    Fl_Button *screen_ = nullptr;
    std::array<Tap,std::size(controls)> taps_{};

    void tap(Tap &key) {
        if (key.id.empty()) return;
        if (key.release != Clock::time_point{} && !send_(key.id,false)) return;
        key.release = send_(key.id,true) ? Clock::now()+std::chrono::milliseconds(100)
                                         : Clock::time_point{};
    }
    // Keep tap targets together even when the ROM is on a wide display.
    void layout() {
        const int span = std::min(1120,w()-24);
        const int left = x()+(w()-span)/2;
        const int gap = span < 880 ? 14 : 22;
        const int space = span - 2*gap - 3*4 - 3*8;
        constexpr int total = [] {
            int sum = 0;
            for (const auto &entry : controls) sum += entry.width;
            return sum;
        }();
        int units = 0, cursor = left;
        for (size_t i=0; i<taps_.size(); ++i) {
            const auto &spec = controls[i];
            const bool service = i < 4;
            const int width = (units+spec.width)*space/total - units*space/total;
            taps_[i].button->resize(cursor,y()+(service ? 14 : 12),width,service ? 36 : 40);
            units += spec.width;
            cursor += width+(i==3 || i==6 ? gap : service ? 4 : 8);
        }
        constexpr int screenWidth = 194;
        const int tools = screen_->visible() ? span-screenWidth-gap : span;
        for (int i=0; i<4; ++i)
            views_[i]->resize(left+tools*i/4+5,y()+68,tools*(i+1)/4-tools*i/4-10,32);
        screen_->resize(left+span-screenWidth,y()+68,screenWidth,32);
    }
    void resize(int X, int Y, int W, int H) override {
        Fl_Widget::resize(X,Y,W,H);
        layout();
        redraw();
    }
    void draw() override {
        if (damage() & FL_DAMAGE_ALL) {
            fl_color(paper);
            fl_rectf(x(),y(),w(),64);
            fl_color(well);
            fl_rectf(x(),y()+64,w(),h()-64);
            fl_color(edge);
            fl_xyline(x(),y()+64,x()+w()-1);
            for (size_t i=1; i<views_.size(); ++i)
                fl_yxline(views_[i]->x()-5,y()+76,y()+92);
        }
        draw_children();
    }
public:
    PlayerControls(Send send, const std::function<void(unsigned)> &open, Click toggleScreen)
        : Fl_Group(0,540,960,104), send_(std::move(send)) {
        for (size_t i=0; i<taps_.size(); ++i) {
            const auto &spec = controls[i];
            auto *key = button(0,0,spec.width,spec.label,[this,i] { tap(taps_[i]); },
                               i < 4 ? Style::Service : Style::Cabinet,spec.icon);
            key->deactivate();
            taps_[i].button = key;
        }
        const char *labels[] = {strings::switches,strings::playfield,strings::performance,strings::devices};
        const Symbol icons[] = {Symbol::Switches,Symbol::Playfield,Symbol::Performance,Symbol::Devices};
        for (unsigned i=0; i<views_.size(); ++i) {
            views_[i] = button(0,0,1,labels[i],[open,i] { open(i); },Style::Tool,icons[i]);
            views_[i]->deactivate();
        }
        screen_ = button(0,0,1,strings::hideSecondScreen,std::move(toggleScreen),
                         Style::DisplayToggle,Symbol::Host);
        screen_->hide();
        end();
        layout();
    }
    void secondScreen(bool available, bool shown) {
        const auto *label = shown ? strings::hideSecondScreen : strings::showSecondScreen;
        if (available && screen_->label() != label) screen_->label(label);
        if (bool(screen_->visible()) == available) return;
        if (available) screen_->show(); else screen_->hide();
        layout();
        redraw();
    }
    void bind(const std::vector<native::quick_switch::Candidate> &inventory) {
        for (auto *view : views_) view->activate();
        for (size_t i=0; i<taps_.size(); ++i) {
            auto &key = taps_[i];
            const auto match = native::quick_switch::resolve(controls[i].key,inventory);
            if (match && !match->manualId.empty()) {
                key.id = match->manualId;
                key.button->activate();
            } else key.button->tooltip(strings::switchUnavailable);
        }
    }
    void releaseDue(Clock::time_point now = Clock::now()) {
        for (auto &key : taps_)
            if (key.release != Clock::time_point{} && now >= key.release && send_(key.id,false))
                key.release = {};
    }
    ~PlayerControls() override { releaseDue(Clock::time_point::max()); }
};
} // namespace kiki::lite::ui
