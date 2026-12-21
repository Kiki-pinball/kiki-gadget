#include "Widgets.h"
#include "Strings.h"
#include "Symbols.h"
#include "Icon.h"
#include "Notices.h"
#include "AlbumData.h"
#include "Preferences.h"
#include "platform/ImportFile.h"
#include "modules/launchpad/about/ContributorCatalog.h"
#include "modules/launchpad/about/AboutComponents.h"
#include "core/AsyncSnapshot.h"
#include <FL/filename.H>
#ifdef _WIN32
#include "platform/windows/WicImage.h"
#include "core/ProductEdition.h"
#else
#include <FL/Fl_JPEG_Image.H>
#endif

#include <FL/Fl.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Text_Display.H>
#include <FL/Fl_Tooltip.H>
#include <FL/Fl_Window.H>
#include <FL/fl_draw.H>
#ifdef _WIN32
#include <FL/platform.H>
#include <dwmapi.h>
#endif

#include <algorithm>
#include <utility>
#include <memory>

namespace kiki::lite::ui {
namespace {
void rounded(int x, int y, int w, int h, int r, Fl_Color color) {
    if (w <= 0 || h <= 0) return;
    fl_color(color);
    fl_rounded_rectf(x, y, w, h, std::min({r,w/2,h/2}));
}

void boxAt(int x, int y, int w, int h, int r, Fl_Color fill, Fl_Color border) {
    rounded(x,y,w,h,r,border);
    rounded(x+1,y+1,w-2,h-2,r-1,fill);
}

void drawText(int x, int y, int w, int h, std::string s, int size, Fl_Color color,
              bool bold, Fl_Align align = FL_ALIGN_LEFT) {
    fl_font(bold ? FL_HELVETICA_BOLD : FL_HELVETICA, size);
    fl_color(color);
    if (!(align & FL_ALIGN_WRAP) && fl_width(s.c_str()) > w) {
        // Keep the leaf of a long path visible. Never cut a UTF-8 character.
        auto start = s.size();
        const auto available = w - fl_width(strings::ellipsis);
        double used = 0;
        while (start > 0) {
            auto i = start - 1;
            while (i && (static_cast<unsigned char>(s[i]) & 0xc0) == 0x80) --i;
            used += fl_width(s.data() + i, static_cast<int>(start - i));
            if (used > available) break;
            start = i;
        }
        s = strings::ellipsis + s.substr(start);
    }
    fl_draw(s.c_str(), x,y,w,h, align | FL_ALIGN_INSIDE | FL_ALIGN_CLIP, nullptr, 0);
}

class Surface final : public Fl_Widget {
    std::function<void(Surface &)> paint_;
public:
    Surface(int x, int y, int w, int h, std::function<void(Surface &)> paint)
        : Fl_Widget(x,y,w,h), paint_(std::move(paint)) {}
    void draw() override { paint_(*this); }
};

void backdrop(int x, int y, int w, int h) {
    for (int row = y; row < y+h; ++row) {
        const float weight = std::max(0.f, 1.f - row / (height * .82f));
        fl_color(fl_color_average(top,paper,weight));
        fl_rectf(x,row,w,1);
    }
}

constexpr auto searchBox = static_cast<Fl_Boxtype>(FL_FREE_BOXTYPE+1);

class Field final : public Fl_Input {
public:
    using Fl_Input::Fl_Input;

    int handle(int event) override {
        const bool empty = !size();
        const int result = Fl_Input::handle(event);
        if (empty != !size() || event == FL_FOCUS || event == FL_UNFOCUS) redraw();
        return result;
    }

    void draw() override {
        Fl_Input::draw();
        if (Fl::focus() == this) {
            fl_color(accent);
            fl_rounded_rect(x(),y(),w()-1,h()-1,7);
        }
        if (box() == searchBox && !size())
            drawText(x()+39,y(),w()-50,h(),strings::searchCards,14,muted,false);
    }
};

class Action final : public Fl_Button {
    Click clicked_;
    Style style_;
    Symbol icon_;
    std::string detail_;
    bool hover_ = false;

    void drawControl(bool hot, bool focus) {
        const bool tool = style_ == Style::Tool, service = style_ == Style::Service;
        const bool start = icon_ == Symbol::Play, action = icon_ == Symbol::ActionKey;
        const bool coin = icon_ == Symbol::Coin;
        const bool screen = style_ == Style::DisplayToggle;
        const auto base = tool || screen ? well : paper;
        const auto highlight = screen ? fl_rgb_color(157,218,255) : coin ? amber : start ? lime : accent;
        const auto fill = screen ? fl_rgb_color(24,81,159) :
                          start ? lime : action ? selected : coin ? fl_rgb_color(67,45,47) : tile;
        const auto disabled = fl_color_average(muted,base,.48f);
        const auto textColor = !active_r() ? disabled : start ? onLime : service && !hot ? muted : ink;
        const auto iconColor = !active_r() ? disabled : start ? onLime : highlight;
        fl_color(base);
        fl_rectf(x(),y(),w(),h());
        if (tool || service) {
            if (hot || focus) boxAt(x(),y(),w(),h(),7,value() ? selected : tile,focus ? accent : edge);
            else if (service) rounded(x(),y(),w(),h(),6,top);
        } else {
            const auto face = !active_r() ? top : value() ? fl_color_average(fill,well,.82f)
                : hot ? fl_color_average(fill,FL_WHITE,.88f) : fill;
            const auto rim = !active_r() ? edge : hot || focus || start ? highlight
                : fl_color_average(highlight,face,action || coin ? .55f : .30f);
            boxAt(x(),y(),w(),h(),8,face,rim);
        }
        const int size = service ? 13 : 14;
        fl_font(FL_HELVETICA_BOLD,size);
        const int span = static_cast<int>(fl_width(label())+.99);
        const bool image = icon_ != Symbol::Blank && w() >= span+32;
        const int offset = value() && active_r() ? 1 : 0;
        const int left = x()+(w()-span-(image ? 26 : 0))/2;
        const bool after = icon_ == Symbol::RightBat;
        if (image) glyph(left+(after ? span+6 : 0),y()+(h()-20)/2+offset,icon_,iconColor);
        drawText(left+(image && !after ? 26 : 0),y()+offset,span+1,h(),label(),
                 size,textColor,true,FL_ALIGN_CENTER);
    }

    void drawCard(bool hot, bool focus) {
        const bool chosen = style_ == Style::Chosen;
        const auto fill = chosen ? selected : hot ? top : well;
        boxAt(x(),y(),w(),h(),9,fill,focus || chosen || hot ? accent : edge);
        drawTile(x()+14,y()+(h()-36)/2,icon_,accent);
        fl_font(FL_HELVETICA,13);
        const bool twoLines = fl_width(detail_.c_str()) > w()-102;
        drawText(x()+62,y()+(twoLines ? 9 : 15),w()-102,22,label(),15,ink,true);
        drawText(x()+62,y()+(twoLines ? 31 : 39),w()-102,twoLines ? 41 : 22,detail_,13,muted,false,
                 FL_ALIGN_LEFT | FL_ALIGN_WRAP);
        const int cx = x()+w()-24, cy = y()+h()/2;
        if (style_ == Style::Route) {
            glyph(cx-10,cy-10,Symbol::Next,hot ? accent : muted);
        } else {
            fl_color(chosen ? accent : muted);
            fl_line_style(FL_SOLID,2);
            fl_arc(cx-7,cy-7,15,15,0,360);
            fl_line_style(0);
            if (chosen) fl_pie(cx-4,cy-4,9,9,0,360);
        }
    }

public:
    Action(int x, int y, int w, int h, const std::string &label, Click clicked, Style style,
           Symbol icon, std::string detail = {})
        : Fl_Button(x,y,w,h), clicked_(std::move(clicked)), style_(style),
          icon_(icon), detail_(std::move(detail)) {
        copy_label(label.c_str());
        if (!clicked_) deactivate();
        callback([](Fl_Widget *widget, void *) {
            // Navigation can retire the calling widget.
            auto action = static_cast<Action *>(widget)->clicked_;
            if (action) action();
        });
    }

    int handle(int event) override {
        // Do not focus the logo on window activation or when About closes.
        if (style_ == Style::Logo && event == FL_FOCUS) {
            if (Fl::event() == FL_PUSH) return 0;
            switch (Fl::event_key()) {
            case FL_Tab: case FL_Left: case FL_Right: case FL_Up: case FL_Down: break;
            default: return 0;
            }
        }
        if (event == FL_ENTER || event == FL_LEAVE) {
            hover_ = event == FL_ENTER;
            if (window()) window()->cursor(hover_ && active_r() ? FL_CURSOR_HAND : FL_CURSOR_DEFAULT);
            redraw();
        }
        if (event == FL_KEYDOWN && (Fl::event_key() == FL_Enter || Fl::event_key() == FL_KP_Enter)
                && Fl::focus() == this && active_r()) {
            do_callback();
            return 1;
        }
        return Fl_Button::handle(event);
    }

    void draw() override {
        const bool primary = style_ == Style::Primary;
        const bool hot = active_r() && (hover_ || value());
        const bool focus = active_r() && Fl::focus() == this && Fl::visible_focus();
        const bool tab = style_ == Style::Tab || style_ == Style::ActiveTab;
        if (style_ == Style::Logo) {
            backdrop(x(),y(),w(),h());
            if (hot) rounded(x(),y(),w(),h(),10,tile);
            if (focus) {
                fl_color(accent);
                fl_rounded_rect(x()+1,y()+1,w()-2,h()-2,9);
            }
            static Fl_RGB_Image logo(brand::pixels.data(),brand::size,brand::size,4);
            logo.scale(36,36);
            logo.draw(x()+4,y()+4);
            return;
        }
        if (style_ == Style::Service || style_ == Style::Cabinet || style_ == Style::Tool ||
            style_ == Style::DisplayToggle) {
            drawControl(hot,focus);
        } else if (!detail_.empty()) {
            drawCard(hot,focus);
        } else {
            const bool flat = style_ == Style::Quiet || tab;
            if (flat) backdrop(x(),y(),w(),h());
            if (style_ == Style::ActiveTab) {
                rounded(x()+6,y()+h()-3,w()-12,3,2,accent);
            } else if (flat) {
                if (hot) rounded(x(),y()+2,w(),h()-4,8,tile);
            } else if (style_ == Style::Stop) {
                const auto fill = value() ? fl_rgb_color(155,27,53) :
                                  hot ? fl_rgb_color(214,48,76) : fl_rgb_color(193,36,64);
                rounded(x(),y(),w(),h(),8,fill);
            } else if (primary) {
                const auto fill = !active_r() ? fl_color_average(lime,well,.42f) :
                    value() ? fl_rgb_color(137,214,96) : hot ? fl_rgb_color(185,247,144) : lime;
                rounded(x(),y(),w(),h(),8,fill);
            } else {
                boxAt(x(),y(),w(),h(),8,hot ? selected : fl_rgb_color(58,35,71),
                      hot || focus ? accent : fl_rgb_color(100,68,119));
            }
            const auto color = primary ? onLime : !active_r() ? fl_color_average(muted,top,.58f) :
                               style_ == Style::Tab ? muted : ink;
            const int size = tab ? 14 : 13;
            const bool bold = primary || tab || style_ == Style::Plain || style_ == Style::Stop;
            const bool image = icon_ != Symbol::Blank;
            fl_font(bold ? FL_HELVETICA_BOLD : FL_HELVETICA,size);
            const int span = std::min(w()-8,static_cast<int>(fl_width(label())+.99) + (image ? 25 : 0));
            const int begin = x() + (w()-span)/2;
            if (image) glyph(icon_ == Symbol::Next ? begin+span-20 : begin,
                             y()+(h()-20)/2,icon_,color);
            drawText(begin+(image && icon_ != Symbol::Next ? 25 : 0),y(),
                     span-(image ? 25 : 0)+1,h(),label(),size,color,bold,FL_ALIGN_CENTER);
        }
        if (focus) {
            fl_color(primary ? onLime : accent);
            fl_line_style(FL_DOT);
            fl_rounded_rect(x()+4,y()+4,w()-8,h()-8,5);
            fl_line_style(0);
        }
    }
};
} // namespace

void showWindow(Fl_Window &window) {
    window.show();
#ifdef _WIN32
    // Older Windows versions simply retain the system caption colors.
    const BOOL dark = TRUE;
    const COLORREF caption = RGB(48,28,62);
    const auto hwnd = fl_xid(&window);
    DwmSetWindowAttribute(hwnd,DWMWA_USE_IMMERSIVE_DARK_MODE,&dark,sizeof dark);
    DwmSetWindowAttribute(hwnd,DWMWA_CAPTION_COLOR,&caption,sizeof caption);
#endif
}

void theme() {
    Fl::scheme("gtk+");
#ifdef _WIN32
    Fl::set_font(FL_HELVETICA, " Segoe UI");
    Fl::set_font(FL_HELVETICA_BOLD, " Segoe UI Semibold");
#endif
    Fl::background(48,28,62);
    Fl::background2(25,14,33);
    Fl::foreground(250,246,255);
    Fl::set_color(FL_SELECTION_COLOR,85,50,99);
    Fl::set_boxtype(FL_FREE_BOXTYPE, [](int x, int y, int w, int h, Fl_Color fill) {
        boxAt(x,y,w,h,7,fill,edge);
    },10,3,20,6);
    Fl::set_boxtype(searchBox, [](int x, int y, int w, int h, Fl_Color fill) {
        boxAt(x,y,w,h,7,fill,edge);
        glyph(x+9,y+(h-20)/2,Symbol::Search,muted);
    },36,3,46,6);
    Fl_Tooltip::color(well);
    Fl_Tooltip::textcolor(ink);
    Fl_Tooltip::size(13);
    Fl_Image::RGB_scaling(FL_RGB_SCALING_BILINEAR);
    Fl_Image::scaling_algorithm(FL_RGB_SCALING_BILINEAR);
    static Fl_RGB_Image icon(brand::pixels.data(),brand::size,brand::size,4);
    Fl_Window::default_icon(&icon);
}

void dialogHeader(int w, const std::string &heading, const std::string &detail) {
    new Surface(0,0,w,90,[](Surface &s) {
        fl_color(top);
        fl_rectf(s.x(),s.y(),s.w(),s.h());
        static Fl_RGB_Image logo(brand::pixels.data(),brand::size,brand::size,4);
        logo.scale(46,46);
        logo.draw(s.x()+left,s.y()+21);
    });
    text(left+62,detail.empty() ? 30 : 12,w-left*2-62,30,heading,20,ink,true)->copy_tooltip(heading.c_str());
    if (!detail.empty()) text(left+62,42,w-left*2-62,39,detail,14,muted,false,true);
    rule(0,90,w);
}

namespace {
class DocumentView final : public Fl_Text_Display {
    Fl_Text_Buffer contents_;
public:
    DocumentView(int x,int y,int w,int h,const char *value) : Fl_Text_Display(x,y,w,h) {
        box(FL_FLAT_BOX);
        color(well);
        textcolor(ink);
        textfont(FL_HELVETICA);
        textsize(14);
        selection_color(selected);
        scrollbar_size(12);
        mVScrollBar->color(well);
        mVScrollBar->selection_color(edge);
        contents_.text(value);
        buffer(contents_);
        wrap_mode(WRAP_AT_BOUNDS,0);
    }
    ~DocumentView() override { buffer(nullptr); }
};
}

PromptWindow::PromptWindow(std::string message,const std::string &action,bool destructive)
    : Fl_Double_Window(564,1,strings::windowTitle) {
    color(paper);
    const bool confirm=!action.empty();
    dialogHeader(w(),confirm ? action : strings::windowTitle,{});
    std::erase(message,'\r');
    fl_font(FL_HELVETICA,14);
    const int inner=w()-2*left;
    int measured=inner-48, lines=0;
    fl_measure(message.c_str(),measured,lines,0);
    // A single long path can exceed the measured width. Keep those messages
    // selectable and scrollable without a scrollbar on short confirmations.
    const bool scroll=measured>inner-48 || lines>190;
    const int area=scroll ? 236 : std::clamp(lines+42,84,236);
    panel(left,106,inner,area);
    if (scroll) new DocumentView(left+14,120,inner-28,area-28,message.c_str());
    else text(left+16,120,inner-32,area-28,message,14,ink,false,true);
    const int y=122+area;
    rule(left,y,inner);
    const int actionWidth=confirm ? 210 : 104;
    if (confirm)
        initial_=button(w()-left-actionWidth-110,y+14,100,strings::cancel,[this]{ hide(); });
    auto *accept=button(w()-left-actionWidth,y+14,actionWidth,confirm ? action : strings::closeLabel,
                        [this,confirm]{ accepted_=confirm; hide(); },destructive ? Style::Stop : Style::Primary);
    if (!confirm) { initial_=accept; accept->shortcut(FL_Enter); }
    end();
    resizable(nullptr);
    size(w(),y+68);
    set_modal();
}

bool PromptWindow::ask(Fl_Window *parent) {
    if (parent) {
        screen_num(parent->screen_num());
        position(parent->x()+(parent->w()-w())/2,parent->y()+(parent->h()-h())/2);
    }
    accepted_=false;
    showWindow(*this);
    initial_->take_focus();
    while (shown()) Fl::wait();
    return accepted_;
}

bool confirmPrompt(const std::string &message,const std::string &action,bool destructive) {
    auto *parent=Fl::modal() ? Fl::modal() : Fl::first_window();
    Fl_Group *group=Fl_Group::current();
    Fl_Group::current(nullptr);
    PromptWindow prompt(message,action,destructive);
    Fl_Group::current(group);
    return prompt.ask(parent);
}

void showAlert(const std::string &message) {
    confirmPrompt(message,{});
}

static Fl_Window *licenseWindow() {
    constexpr int w=680, h=508;
    auto *window=new Fl_Double_Window(w,h,strings::licenseWindow);
    window->color(paper);
    dialogHeader(w,strings::windowTitle,strings::credits);
    text(left,105,w-left*2,26,strings::legalHeading,16,ink,true);
    panel(left,141,w-left*2,h-222);
    auto *view=new DocumentView(left+14,153,w-left*2-28,h-246,notices);
    rule(left,h-65,w-left*2);
    button(w-left-104,h-52,104,strings::closeLabel,[window] { window->hide(); },Style::Primary);
    window->end();
    window->resizable(view);
    window->size_range(w,h);
    window->set_modal();
    return window;
}

namespace {
namespace about = native::about;

void present(Fl_Window *dialog) {
    std::unique_ptr<Fl_Window> window(dialog);
    showWindow(*window);
    while (window->shown()) Fl::wait();
}

void showAlbum() {
#ifdef _WIN32
    native::wic_image::Image photo;
    if (!native::wic_image::decode({}, &photo, albumJpeg, sizeof(albumJpeg))) return;
    for (size_t i=0; i<photo.pixels.size(); i+=4) std::swap(photo.pixels[i],photo.pixels[i+2]);
    Fl_RGB_Image image(photo.pixels.data(),photo.width,photo.height,4);
#else
    Fl_JPEG_Image image(nullptr,albumJpeg,sizeof(albumJpeg));
#endif
    image.scale(444,386);
    auto *window=new Fl_Double_Window(488,526,strings::licenseWindow);
    window->color(paper);
    dialogHeader(488,native::utf8(about::dedication),native::utf8(about::memory));
    new Surface(left,94,444,386,[&image](Surface &s) { image.draw(s.x(),s.y()); });
    button(362,482,104,strings::closeLabel,[window] { window->hide(); },Style::Primary);
    window->end();
    window->set_modal();
    present(window);
}

class AboutWindow final : public Fl_Double_Window {
    using Rows = std::vector<about::ComponentRow>;
    std::vector<Fl_Widget *> values;
    Fl_Button *copyButton = nullptr;
    std::string details;
#ifdef _WIN32
    AsyncSnapshot<Rows> load;
    static void poll(void *data) {
        auto &self=*static_cast<AboutWindow *>(data);
        try {
            if (auto rows=self.load.take()) {
                self.details="Edition: Lite\r\n"+native::utf8(about::clipboardText(*rows));
                for (size_t i=0; i<rows->size(); ++i)
                    self.values[i]->copy_label(native::utf8((*rows)[i].value).c_str());
                self.copyButton->activate();
            } else Fl::repeat_timeout(.1,poll,data);
        } catch (const std::exception &) {
            for (auto *value:self.values) value->copy_label("Could not read details");
        }
    }
public:
    ~AboutWindow() override { Fl::remove_timeout(poll,this); }
#endif
public:
    AboutWindow() : Fl_Double_Window(680,346+44*about::repositoryRows(),strings::licenseWindow) {
        color(paper);
        dialogHeader(w(),strings::windowTitle,"v" ABOUT_VERSION "   /   " + std::string(strings::credits));
        Rows rows;
#ifdef _WIN32
        Installation host;
        about::InstalledComponents files;
        if (loadSelection(preferenceFile(),host) && !host.plugins.empty()) {
            auto dir=host.plugins/"kiki";
            files={(dir/KIKI_ENGINE_FILE).wstring(),(dir/kiki::product::edition.plugin).wstring()};
        }
        auto version=native::wide(ABOUT_VERSION);
        rows=about::loadingComponentRows(version,files);
        load.request([version,files](const auto &cancel) {
            return about::componentRows(version,files,&cancel);
        });
#else
        Installation host;
        const bool selected=loadSelection(preferenceFile(),host);
        rows={{L"Gadget Lite",native::wide("v" ABOUT_VERSION),{}},
              {L"Visual Pinball",selected ? host.version : L"not selected",{}},
              {L"VPX support",host.hasKiki ? L"installed" : L"not detected",{}},
              {L"Runtime library",native::wide(KIKI_ENGINE_FILE),{}}};
        for (const auto &row:rows) details+=native::utf8(row.label+L": "+row.value+L"\n");
#endif
        panel(left,102,w()-2*left,142);
        text(38,110,600,24,native::utf8(about::installedTitle),16,ink,true);
        int y=138;
        for (const auto &row:rows) {
            text(38,y,136,23,native::utf8(row.label));
            values.push_back(text(174,y,466,23,native::utf8(row.value),13,muted));
            y+=23;
        }
        text(left,252,600,24,native::utf8(about::projectsTitle),16,ink,true);
        int index=0;
        for (const auto &repo:about::repositories()) {
            button(left+322*(index%about::columns),280+44*(index/about::columns),314,
                   native::utf8(repo.name),[url=native::utf8(repo.url)] { fl_open_uri(url.c_str()); });
            ++index;
        }
        button(left,h()-52,120,strings::licenses,[] { present(licenseWindow()); });
        button(152,h()-52,88,"=^.^=",showAlbum);
        copyButton=button(396,h()-52,144,"Copy details",[this] {
            Fl::copy(details.c_str(),static_cast<int>(details.size()),1);
            copyButton->copy_label("Copied");
        });
#ifdef _WIN32
        copyButton->deactivate();
        Fl::add_timeout(.1,poll,this);
#endif
        button(550,h()-52,108,strings::closeLabel,[this] { hide(); },Style::Primary);
        end();
        set_modal();
    }
};
}

Fl_Window *aboutWindow() { return new AboutWindow; }

void frame(Tab tab, Click setup, Click add, Click games, Click guide, Click insider) {
    new Surface(0,0,width,height,[](Surface &s) { backdrop(s.x(),s.y(),s.w(),s.h()); });
    auto *logo = new Action(left-4,8,44,44,strings::aboutTip,guide ? Click([] { present(aboutWindow()); }) : Click{},
                            Style::Logo,Symbol::Blank);
    logo->tooltip(strings::aboutTip);
    text(left+45,9,92,24,strings::brand,21,ink,true);
    text(left+46,33,94,16,strings::edition,11,muted);
    rule(0,60,width);
    new Action(160,1,78,59,strings::setup,std::move(setup),tab == Tab::Setup ? Style::ActiveTab : Style::Tab,Symbol::Blank);
    auto *addTab = new Action(240,1,120,59,strings::addGame,std::move(add),
                              tab == Tab::Add ? Style::ActiveTab : Style::Tab,Symbol::Blank);
    auto *gamesTab = new Action(362,1,83,59,strings::games,std::move(games),
                                tab == Tab::Games ? Style::ActiveTab : Style::Tab,Symbol::Blank);
#ifdef _WIN32
    new Action(447,1,60,59,strings::ic,std::move(insider),
               tab == Tab::IC ? Style::ActiveTab : Style::Tab,Symbol::Blank);
#else
    (void)insider;
#endif
    for (auto *item : {addTab,gamesTab})
        if (!item->active()) item->tooltip(strings::chooseVpxFirst);
    button(right-182,11,182,strings::createTableLink,std::move(guide),Style::Quiet,Symbol::Guide)
        ->tooltip(strings::createTableUrl);
    rule(left,footer-14,content);
}

void panel(int x, int y, int w, int h, Fl_Color color, Fl_Color border) {
    new Surface(x,y,w,h,[=](Surface &s) { boxAt(s.x(),s.y(),s.w(),s.h(),10,color,border); });
}

void rule(int x, int y, int w) {
    new Surface(x,y,w,1,[=](Surface &s) {
        fl_color(edge);
        fl_rectf(s.x(),s.y(),s.w(),1);
    });
}

Fl_Widget *text(int x, int y, int w, int h, const std::string &label, int size, Fl_Color color,
                bool bold, bool wrap) {
    auto *widget = new Surface(x,y,w,h,[=](Surface &s) {
        drawText(s.x(),s.y(),s.w(),s.h(),s.label() ? s.label() : "",size,s.labelcolor(),bold,s.align());
    });
    widget->align(FL_ALIGN_INSIDE | (wrap ? FL_ALIGN_LEFT | FL_ALIGN_WRAP : FL_ALIGN_LEFT));
    widget->labelcolor(color);
    widget->copy_label(label.c_str());
    return widget;
}

void title(const std::string &heading, const std::string &subtitle) {
    text(left,76,content,34,heading,24,ink,true);
    text(left,113,content,23,subtitle,14,muted);
}

void symbol(int x, int y, Symbol kind, Fl_Color color) {
    new Surface(x,y,36,36,[=](Surface &s) { drawTile(s.x(),s.y(),kind,color); });
}

void notice(int y, const std::string &detail, Symbol kind, Fl_Color color) {
    panel(left,y,content,54,note);
    new Surface(left+14,y+17,20,20,[=](Surface &s) { glyph(s.x(),s.y(),kind,color); });
    text(left+45,y+5,content-60,44,detail,13,color == amber ? amber : muted,false,true);
}

void item(int x, int y, int w, Symbol icon, const std::string &label, const std::string &detail,
          Fl_Color color) {
    symbol(x+14,y+17,icon,color);
    text(x+62,y+12,w-76,22,label,15,ink,true)->copy_tooltip(label.c_str());
    text(x+62,y+36,w-76,22,detail,13,muted)->copy_tooltip(detail.c_str());
}

Fl_Input *input(int x, int y, int w, const std::string &value, bool search) {
    auto *field = new Field(x,y,w,36);
    field->textsize(14);
    field->value(value.c_str());
    field->box(search ? searchBox : FL_FREE_BOXTYPE);
    field->color(well);
    field->textcolor(ink);
    field->cursor_color(accent);
    field->selection_color(selected);
    return field;
}

Fl_Button *button(int x, int y, int w, const std::string &label, Click clicked,
                  Style style, Symbol icon) {
    return new Action(x,y,w,38,label,std::move(clicked),style,icon);
}

Fl_Button *card(int x, int y, int w, Symbol icon, const std::string &label,
                const std::string &detail, Click clicked, Style style) {
    auto *action = new Action(x,y,w,80,label,std::move(clicked),style,icon,detail);
    action->copy_tooltip(detail.c_str());
    return action;
}

void bar(int y, const unsigned &percent) {
    new Surface(left,y,content,12,[&percent](Surface &s) {
        // FLTK uses inclusive pixel bounds. A radius of 6 on a 12px bar
        // crosses the corner arcs and violates X11's convex fill contract.
        constexpr int radius = 4;
        rounded(s.x(),s.y(),s.w(),s.h(),radius,well);
        rounded(s.x(),s.y(),static_cast<int>(s.w()*std::min(percent,100u)/100),s.h(),radius,lime);
    });
}
} // namespace kiki::lite::ui
