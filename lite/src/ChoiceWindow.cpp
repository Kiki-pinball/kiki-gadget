#include "ChoiceWindow.h"
#include "Widgets.h"
#include "Strings.h"
#include "platform/windows/PortableEnvironment.h"
#include <FL/Fl.H>
#include <FL/Fl_Check_Button.H>
#include <FL/Fl_Hold_Browser.H>
#include <FL/fl_draw.H>
#include <FL/platform.H>
#include <algorithm>

namespace kiki::lite::ui {
namespace {
constexpr int dialogWidth=564, inner=dialogWidth-2*left;
constexpr int rowHeight=66;
class Remember final : public Fl_Check_Button {
public:
    using Fl_Check_Button::Fl_Check_Button;
    void draw() override {
        const int cy=y()+h()/2;
        fl_color(paper);
        fl_rectf(x(),y(),w(),h());
        fl_color(value() ? lime : muted);
        fl_rounded_rectf(x()+2,cy-8,17,17,4);
        if (value()) {
            fl_color(onLime);
            fl_line_style(FL_SOLID,2);
            fl_line(x()+6,cy,x()+9,cy+3,x()+15,cy-3);
            fl_line_style(0);
        } else {
            fl_color(well);
            fl_rounded_rectf(x()+3,cy-7,15,15,3);
        }
        fl_color(ink);
        fl_font(FL_HELVETICA,14);
        fl_draw(label(),x()+28,y(),w()-29,h(),FL_ALIGN_INSIDE|FL_ALIGN_LEFT);
        if (Fl::focus()==this && Fl::visible_focus()) draw_focus();
    }
};

class Options final : public Fl_Hold_Browser {
    std::vector<std::string> details_;
    int item_height(void *) const override { return rowHeight; }
    int item_width(void *) const override { return 0; }
    int incr_height() const override { return rowHeight; }
    void item_draw(void *item,int x,int y,int w,int h) const override {
        const bool chosen=item_selected(item);
        const auto &detail=details_[lineno(item)-1];
        fl_color(chosen ? ui::selected : well);
        fl_rounded_rectf(x+1,y+3,w-3,h-6,9);
        fl_color(chosen ? accent : edge);
        fl_rounded_rect(x+1,y+3,w-4,h-7,9);
        const int cy=y+h/2;
        fl_color(chosen ? accent : muted);
        fl_arc(x+17,cy-8,16,16,0,360);
        if (chosen) fl_pie(x+21,cy-4,8,8,0,360);
        const auto align=FL_ALIGN_LEFT|FL_ALIGN_INSIDE|FL_ALIGN_CLIP;
        fl_font(FL_HELVETICA_BOLD,15);
        fl_color(ink);
        fl_draw(item_text(item),x+47,detail.empty()?y:y+8,w-62,detail.empty()?h:23,align,nullptr,0);
        if (!detail.empty()) {
            fl_font(FL_HELVETICA,13);
            fl_color(muted);
            const bool wrap=fl_width(detail.c_str())>w-62;
            fl_draw(detail.c_str(),x+47,y+(wrap?27:30),w-62,wrap?34:24,align|FL_ALIGN_WRAP,nullptr,0);
        }
    }
public:
    Options(int y,const ChoiceWindow::Items &items,int current)
        : Fl_Hold_Browser(left,y,inner,static_cast<int>(std::min<size_t>(items.size(),5))*rowHeight) {
        box(FL_FLAT_BOX);
        color(paper);
        selection_color(paper);
        format_char(0);
        has_scrollbar(Fl_Browser_::VERTICAL);
        scrollbar_size(12);
        scrollbar.color(well);
        scrollbar.selection_color(edge);
        int chosen=1;
        for (const auto &item : items) {
            details_.push_back(native::utf8(item.detail));
            add(native::utf8(item.title).c_str());
            if (item.id==current) chosen=size();
        }
        value(chosen);
        topline(std::max(1,chosen-2));
    }
};
}

ChoiceWindow::ChoiceWindow(const std::string &heading, const std::string &instruction,
                           const std::string &detail, const Items &items, int current,
                           const char *confirm, bool remember)
    : Fl_Double_Window(dialogWidth,1) {
    color(paper);
    copy_label(strings::windowTitle);
    dialogHeader(dialogWidth,heading,instruction);
    int y=104;
    if (!detail.empty()) {
        auto body=detail;
        std::erase(body,'\r');
        fl_font(FL_HELVETICA,14);
        int w=inner,h=0;
        fl_measure(body.c_str(),w,h,0);
        text(left,y,inner,h+5,body,14,accent,false,true);
        y+=h+15;
    }
    for (const auto &item : items) ids_.push_back(item.id);
    list_=new Options(y,items,current);
    y+=list_->h()+14;
    rule(left,y,inner);
    if (remember) {
        remember_=new Remember(left,y+14,235,38,strings::rememberChoice);
    }
    button(dialogWidth-left-222,y+14,100,strings::cancel,[this]{ hide(); });
    auto *accept=button(dialogWidth-left-112,y+14,112,confirm,[this]{
        const int row=list_->value();
        if (row<=0 || row>static_cast<int>(ids_.size())) return;
        result_=ids_[row-1];
        hide();
    },Style::Primary);
    accept->shortcut(FL_Enter);
    end();
    resizable(nullptr);
    size(dialogWidth,y+68);
    set_modal();
}

int ChoiceWindow::ask(HWND owner) {
    if (ids_.empty()) return native::choice::kDismissed;
    if (auto *parent=fl_find(owner)) {
        screen_num(parent->screen_num());
        position(parent->x()+(parent->w()-w())/2,parent->y()+(parent->h()-h())/2);
    }
    showWindow(*this);
    list_->take_focus();
    while (shown()) Fl::wait();
    return result_;
}

bool ChoiceWindow::remembered() const {
    return result_ && remember_ && remember_->value();
}

} // namespace kiki::lite::ui

namespace kiki::native::choice {
// The shared display prompts pass only ordinary choices. Never bypass a
// verification requirement if another caller is added to Lite later.
int show(HWND owner, const std::wstring &title, const std::wstring &instruction,
         const std::wstring &detail, const std::vector<Item> &items,
         int current, DialogTheme, Verification *verification) {
    if (!owner || items.empty() || verification) return kDismissed;
    for (const auto &item : items)
        if (!item.id || item.title.empty() || item.requiresVerification || item.hideUnlessVerified)
            return kDismissed;
    lite::ui::ChoiceWindow prompt(utf8(title),utf8(instruction),utf8(detail),
                                  items,current,lite::strings::confirmChoice);
    return prompt.ask(owner);
}
} // namespace kiki::native::choice
