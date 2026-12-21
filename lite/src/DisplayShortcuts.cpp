#include "Wizard.h"
#include "Widgets.h"
#include "Strings.h"
#include "platform/windows/DisplayShortcutDialogs.h"
#include <FL/Fl.H>
#include <FL/Fl_Box.H>
#include <FL/fl_draw.H>
#include <FL/platform.H>
#include <commctrl.h>

namespace kiki::lite::ui {
using namespace native;
namespace {
using json::Value;
namespace da=display_action;
constexpr UINT_PTR timer=0x4B44;
constexpr UINT execute=WM_APP+0x564;

std::string key(int i) { return utf8(bindings::kActionIds[i+DisplayShortcuts::first]); }
Value number(int v) { return Value(json::Number{std::to_string(v)}); }

bool valid(const DisplayShortcuts::Rows &rows) {
    for (size_t i=0;i<rows.size();++i) {
        const auto &row=rows[i];
        const auto k=bindings::decode(row.keyboard), j=bindings::decode(row.gamepad);
        if ((!row.keyboard.empty() && (!k.code || k.kind!=L'K' || (k.code==VK_F8 && !k.modifiers))) ||
            (!row.gamepad.empty() && (!j.code || j.kind!=L'J'))) return false;
        for (size_t n=0;n<i;++n)
            if (bindings::conflicts(row.keyboard,rows[n].keyboard) ||
                bindings::conflicts(row.gamepad,rows[n].gamepad)) return false;
    }
    return true;
}
bool getValue(const Value &item,const char *field,int &result) {
    uint64_t value=0;
    const auto *v=item.find(field);
    if (!v || !v->unsignedInteger(&value) || value>1000) return false;
    result=static_cast<int>(value);
    return true;
}
}

DisplayShortcuts::DisplayShortcuts() {
    for (size_t i=0;i<rows.size();++i) rows[i].display=da::defaultForBinding(first+i);
}
DisplayShortcuts::~DisplayShortcuts() {
    if (window_) {
        KillTimer(window_,timer);
        RemoveWindowSubclass(window_,proc,timer);
    }
}

bool DisplayShortcuts::load(const fs::path &file) {
    readable_=false;
    Value doc;
    if (!readSettings(file,doc)) return false;
    const auto *root=doc.find("displayShortcuts");
    if (root && !root->isObject()) return false;
    auto next=DisplayShortcuts{}.rows;
    for (int i=0;root && i<int(rows.size());++i) {
        const auto *entry=root->find(key(i));
        if (!entry) continue;
        if (!entry->isObject()) return false;
        auto &row=next[i];
        auto get=[&](const char *field){ return wide(achievements::text(*entry,field)); };
        row.keyboard=get("keyboard"); row.gamepad=get("controller");
        auto &action=row.display;
        action.monitorPath=get("monitorPath"); action.monitorName=get("monitorName");
        action.behavior=da::parseBehavior(get("behavior"));
        if (get("behavior")!=da::storedBehavior(action.behavior) ||
            !getValue(*entry,"first",action.first) || !getValue(*entry,"second",action.second)) return false;
    }
    if (!valid(next)) return false;
    rows=std::move(next);
    original_=root?json::encode(*root):"";
    readable_=true;
    return true;
}

bool DisplayShortcuts::save(const fs::path &file) {
    Value doc;
    if (!readable_ || !valid(rows) || !readSettings(file,doc)) return false;
    const auto *prior=doc.find("displayShortcuts");
    if ((prior?json::encode(*prior):"")!=original_) return false;
    auto data=prior?prior->object():Value::Object{};
    for (int i=0;i<int(rows.size());++i) {
        const auto &row=rows[i];
        const auto &action=row.display;
        auto entry=data[key(i)].object();
        entry["keyboard"]=Value(utf8(row.keyboard));
        entry["controller"]=Value(utf8(row.gamepad));
        entry["monitorPath"]=Value(utf8(action.monitorPath));
        entry["monitorName"]=Value(utf8(action.monitorName));
        entry["behavior"]=Value(utf8(da::storedBehavior(action.behavior)));
        entry["first"]=number(action.first);
        entry["second"]=number(action.second);
        data[key(i)]=Value(std::move(entry));
    }
    auto root=doc.object();
    root["displayShortcuts"]=Value(data);
    if (!writeSettings(file,std::move(root))) return false;
    original_=json::encode(Value(data));
    sync();
    return true;
}

int DisplayShortcuts::match(bindings::Input input) const {
    if (readable_ && input.code)
        for (int i=0;i<int(rows.size());++i)
            if (bindings::decode(rows[i].keyboard)==input || bindings::decode(rows[i].gamepad)==input) return i;
    return -1;
}

void DisplayShortcuts::consume(bindings::Input input) {
    if (bindings::capturing()) { auto accept=bindings::captureConsumer; accept(input); return; }
    if (busy_ || !allowed_() || !IsWindowEnabled(window_)) return;
    const int row=match(input);
    if (row>=0) PostMessageW(window_,execute,row,0);
}

LRESULT CALLBACK DisplayShortcuts::proc(HWND hwnd,UINT message,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data) {
    auto &self=*reinterpret_cast<DisplayShortcuts *>(data);
    switch (message) {
    case WM_INPUT:
        if (auto input=self.monitor_.read(reinterpret_cast<HRAWINPUT>(lp))) self.consume(*input);
        break;
    case WM_TIMER:
        if (wp==timer) {
            self.monitor_.pollControllers([&](auto input){self.consume(input);});
            return 0;
        }
        break;
    case execute:
        if (wp<self.rows.size() && !self.busy_ && !bindings::capturing() && self.allowed_() &&
            IsWindowEnabled(hwnd)) self.run(int(wp));
        return 0;
    case WM_NCDESTROY:
        self.monitor_.stop();
        self.window_=nullptr;
        RemoveWindowSubclass(hwnd,proc,timer);
        break;
    }
    return DefSubclassProc(hwnd,message,wp,lp);
}
void DisplayShortcuts::attach(HWND hwnd,std::function<bool()> allowed) {
    if (!SetWindowSubclass(hwnd,proc,timer,reinterpret_cast<DWORD_PTR>(this))) {
        showAlert(strings::displayCaptureError); return;
    }
    window_=hwnd;
    allowed_=std::move(allowed);
    sync();
}

void DisplayShortcuts::sync() {
    if (!window_) return;
    bool keyboard=false, controller=false;
    for (const auto &row:rows) {
        keyboard|=!row.keyboard.empty();
        controller|=!row.gamepad.empty();
    }
    if (!keyboard) monitor_.stop();
    else if (!monitor_.start(window_)) showAlert(strings::displayCaptureError);
    if (controller) SetTimer(window_,timer,25,nullptr);
    else KillTimer(window_,timer);
}

bool DisplayShortcuts::capture(bool controller,std::wstring &value) {
    if (!window_ || !monitor_.start(window_)) { showAlert(strings::displayCaptureError); return false; }
    if (controller) SetTimer(window_,timer,25,nullptr);
    busy_=true;
    bool ok=bindings::capture(window_,controller,&value);
    busy_=false;
    sync();
    return ok;
}
bool DisplayShortcuts::configure(da::Action &action) {
    busy_=true;
    bool ok=display_dialog::configure(tool_theme::dialogForPalette(L"purple"),window_,action);
    busy_=false;
    return ok;
}
void DisplayShortcuts::run(int row) {
    if (!window_ || !readable_ || busy_) return;
    busy_=true;
    const auto &action=rows.at(row).display;
    if (action.behavior==da::Behavior::Ask) {
        const auto ask=action.kind==da::Kind::Scaling ? display_dialog::changeDisplayScaling :
                                                      display_dialog::rotatePlayfieldDisplay;
        ask(tool_theme::dialogForPalette(L"purple"),window_,[](const auto &){});
    } else {
        std::wstring error;
        if (!display::applyAction(action,&error)) showAlert(utf8(error));
    }
    busy_=false;
}

namespace {
// Keep both lines in the same clickable area. The tooltip retains the
// complete monitor name and the longer Windows orientation descriptions.
class BindingButton final : public Fl_Button {
    Click configure_;
    std::string summary_;
    bool hover_=false;
public:
    BindingButton(int y,const char *name,const da::Action &action,Click configure)
        : Fl_Button(left+4,y+4,240,50,name),configure_(std::move(configure)) {
        copy_tooltip(utf8(da::summary(action)).c_str());
        if (action.behavior==da::Behavior::Ask) summary_=strings::displayAsk;
        else if (action.monitorPath.empty()) summary_=strings::displayMissing;
        else {
            const auto unit=action.kind==da::Kind::Scaling?strings::percentSign:strings::degreeSign;
            auto values=std::to_string(action.first)+unit;
            if (action.behavior==da::Behavior::Toggle)
                values+=strings::toggleSeparator+std::to_string(action.second)+unit;
            auto name=utf8(action.monitorName);
            fl_font(FL_HELVETICA,12);
            auto available=w()-26-fl_width(values.c_str());
            if (fl_width(name.c_str())>available) {
                while (!name.empty() && fl_width(name.c_str())>available-14) {
                    auto pos=name.size()-1;
                    while (pos && (static_cast<unsigned char>(name[pos])&0xc0)==0x80) --pos;
                    name.resize(pos);
                }
                name+=strings::ellipsis;
            }
            summary_=name+"   "+values;
        }
        callback([](Fl_Widget *w,void *) { auto action=static_cast<BindingButton *>(w)->configure_; action(); });
    }
    int handle(int event) override {
        if (event==FL_ENTER || event==FL_LEAVE) { hover_=event==FL_ENTER; redraw(); }
        return Fl_Button::handle(event);
    }
    void draw() override {
        fl_color(hover_ || value()?tile:well);
        fl_rounded_rectf(x(),y(),w(),h(),7);
        fl_color(ink); fl_font(FL_HELVETICA_BOLD,14);
        auto align=FL_ALIGN_INSIDE|FL_ALIGN_LEFT|FL_ALIGN_CLIP;
        fl_draw(label(),x()+8,y()+4,w()-16,20,align);
        fl_color(muted); fl_font(FL_HELVETICA,12);
        fl_draw(summary_.c_str(),x()+8,y()+25,w()-16,19,align);
        fl_color(accent);
        if (Fl::focus()==this && Fl::visible_focus()) fl_rounded_rect(x(),y(),w()-1,h()-1,7);
    }
};

// The caption is the first group in the window. On activation FLTK asks each
// group for a default focus target, even when the user only moved the window.
// Enter the caption by keyboard navigation, never as that default target.
class CaptionGroup final : public Fl_Group {
public:
    using Fl_Group::Fl_Group;
    int handle(int event) override {
        if (event==FL_FOCUS) {
            switch (Fl::event_key()) {
            case FL_Tab: case FL_Left: case FL_Right: case FL_Up: case FL_Down: break;
            default: return 0;
            }
        }
        return Fl_Group::handle(event);
    }
};

class CaptionButton final : public Fl_Button {
    int index_;
    Click click_,configure_;
    bool hover_=false;

    void invoke(Click action) {
        // Clear before the action opens a modal loop or hides the window.
        hover_=false;
        value(0);
        if (Fl::focus()==this) Fl::focus(nullptr);
        redraw();
        action();
    }
public:
    CaptionButton(int x,int index,const char *description,Click click,Click configure={})
        : Fl_Button(x,0,buttonWidth,captionHeight),index_(index),click_(std::move(click)),
          configure_(std::move(configure)) {
        tooltip(description);
        callback([](Fl_Widget *w,void *) {
            auto &button=*static_cast<CaptionButton *>(w);
            button.invoke(button.click_);
        });
    }
    int handle(int event) override {
        if (event==FL_ENTER || event==FL_LEAVE) { hover_=event==FL_ENTER; redraw(); }
        // Let mouse clicks leave the active field alone. Keyboard navigation
        // can still focus and activate each button with Tab and Space.
        if (event==FL_FOCUS && Fl::event()==FL_PUSH) return 0;
        if (event==FL_UNFOCUS || event==FL_HIDE) { hover_=false; redraw(); }
        if (event==FL_PUSH && Fl::event_button()!=FL_LEFT_MOUSE) {
            if (Fl::event_button()==FL_RIGHT_MOUSE && configure_) invoke(configure_);
            return 1;
        }
        return Fl_Button::handle(event);
    }
    void draw() override {
        fl_color(hover_ || value() ? (index_==4?fl_rgb_color(190,38,71):tile) : well);
        fl_rectf(x(),y(),w(),h());
        const int cx=x()+w()/2, cy=y()+h()/2;
        fl_color(index_<2?accent:ink);
        if (index_==0) {
            fl_font(FL_HELVETICA_BOLD,16);
            fl_draw(strings::percentSign,x(),y(),w(),h(),FL_ALIGN_CENTER);
        } else if (index_==1) {
            fl_line_style(FL_SOLID,2);
            fl_arc(cx-7,cy-7,14,14,55,355);
            fl_line(cx+1,cy-7,cx+6,cy-5,cx+4,cy-1);
            fl_line_style(0);
        } else if (index_==2) fl_line(cx-5,cy,cx+5,cy);
        else if (index_==3) {
            if (window()->shown() && IsZoomed(fl_xid(window()))) {
                fl_rect(cx-5,cy-3,9,9);
                fl_line(cx-3,cy-5,cx+5,cy-5,cx+5,cy+3);
            } else fl_rect(cx-5,cy-5,11,11);
        } else {
            fl_line(cx-5,cy-5,cx+5,cy+5);
            fl_line(cx-5,cy+5,cx+5,cy-5);
        }
        if (Fl::focus()==this && Fl::visible_focus()) fl_rect(x()+2,y()+2,w()-4,h()-4);
    }
};
}
void Wizard::caption() {
    begin();
    caption_=new CaptionGroup(0,0,width,captionHeight);
    caption_->box(FL_FLAT_BOX); caption_->color(well);
    text(14,0,240,captionHeight,strings::windowTitle,13,muted);
    auto *stretch=new Fl_Box(260,0,82,captionHeight);
    caption_->resizable(stretch);
    const char *tips[]={strings::displayScaleTip,strings::displayRotateTip};
    for (int n=0;n<2;++n) {
        const int row=n+2;
        new CaptionButton(width-controlsWidth+n*buttonWidth,n,tips[n],[this,row]{
            if (job_) return;
            const auto &a=displays_.rows[row].display;
            if (!displays_.enabled() || (a.behavior!=da::Behavior::Ask && a.monitorPath.empty()))
                configureShortcut(row);
            else displays_.run(row);
        },[this,row]{if (!job_) configureShortcut(row);});
    }
    new CaptionButton(width-3*buttonWidth,2,strings::minimize,[this]{PostMessageW(fl_xid(this),WM_SYSCOMMAND,SC_MINIMIZE,0);});
    new CaptionButton(width-2*buttonWidth,3,strings::maximize,[this]{
        const auto hwnd=fl_xid(this);
        ShowWindow(hwnd,IsZoomed(hwnd)?SW_RESTORE:SW_MAXIMIZE);
    });
    new CaptionButton(width-buttonWidth,4,strings::closeLabel,[this]{close();});
    updateBadge_=button(width-controlsWidth-updateBadgeWidth,5,updateBadgeWidth-6,strings::actionsAvailable,
                        [this]{checkUpdates();},Style::Tool,Symbol::Download);
    updateBadge_->size(updateBadge_->w(),27);
    updateBadge_->copy_tooltip(strings::actionsTitle);
    updateBadge_->hide();
    caption_->end();
    end();
}

void Wizard::saveShortcuts(DisplayShortcuts::Rows rows) {
    if (!valid(rows)) { showAlert(strings::displayConflict); return; }
    std::swap(displays_.rows,rows);
    if (!displays_.save(preferences_)) {
        std::swap(displays_.rows,rows);
        showAlert(strings::displaySaveError);
    }
    if (page_==Page::Shortcuts) go(Page::Shortcuts);
}

void Wizard::configureShortcut(int row) {
    if (!displays_.enabled()) { showAlert(strings::displayInvalid); return; }
    auto rows=displays_.rows;
    if (displays_.configure(rows[row].display)) saveShortcuts(std::move(rows));
}

void Wizard::shortcuts() {
    title(strings::displayTitle,strings::displayHint);
    back(host_.executable.empty()?Page::Welcome:Page::Home);
    if (!displays_.enabled()) {notice(body,strings::displayInvalid,Symbol::Error,amber);return;}
    text(left+9,148,242,21,strings::displayAction,12,muted,true);
    text(290,148,125,21,strings::displayKeyboard,12,muted,true);
    text(474,148,162,21,strings::displayController,12,muted,true);
    const char *names[]={strings::displayScale,strings::displayRotate,strings::displayScaleAlt,strings::displayRotateAlt};
    for (int row=0; row<4; ++row) {
        const int y=174+row*64;
        const auto &binding=displays_.rows[row];
        panel(left,y,content,58);
        new BindingButton(y,names[row],binding.display,[this,row]{configureShortcut(row);});
        for (bool controller : {false,true}) {
            const auto label=utf8(bindings::label(controller?binding.gamepad:binding.keyboard));
            auto *assign=button(controller?462:276,y+10,controller?221:178,label,[this,row,controller]{
                auto rows=displays_.rows;
                auto &value=controller?rows[row].gamepad:rows[row].keyboard;
                if (displays_.capture(controller,value)) saveShortcuts(std::move(rows));
            });
            assign->copy_tooltip(label.c_str());
        }
        Click clear;
        if (!binding.keyboard.empty() || !binding.gamepad.empty()) clear=[this,row]{
            auto rows=displays_.rows;
            rows[row].keyboard.clear(); rows[row].gamepad.clear();
            saveShortcuts(std::move(rows));
        };
        button(right-82,y+10,75,strings::displayClear,std::move(clear),Style::Plain);
    }
    text(128,footer,578,38,strings::displayCaption,13,muted,false,true);
}
} // namespace kiki::lite::ui
