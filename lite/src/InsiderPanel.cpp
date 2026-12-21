#include "Wizard.h"
#include "Widgets.h"
#include "Strings.h"
#include "modules/diagnostics/ic_player/IcPlayerIdentity.h"
#include <FL/platform.H>
#include <commdlg.h>
#include "Staging.h"
#include "modules/launchpad/artwork/InsiderArtworkDownload.h"
#include "platform/windows/RecordedTime.h"
#include <FL/Fl_Choice.H>
#include <FL/Fl_Hold_Browser.H>
#include <FL/Fl_Check_Button.H>
#include <FL/fl_draw.H>
#include <gdiplus.h>
#include <shlwapi.h>
#include <shellapi.h>

namespace kiki::lite::ui {
using namespace native;
namespace {
class Choice final : public Fl_Choice {
public:
    std::function<void(int)> changed;
    Choice(int x,int y,int w,const std::vector<std::string> &items,int current)
        : Fl_Choice(x,y,w,36) {
        box(FL_FLAT_BOX);
        color(tile); textcolor(ink); textsize(14); selection_color(selected);
        for (const auto &item : items) {
            // replace() treats player names as literal text, including slashes.
            int i = add(" ");
            replace(i,item.c_str());
        }
        if (items.empty()) deactivate();
        else value(current);
        callback([](Fl_Widget *widget,void *) {
            auto *choice = static_cast<Choice *>(widget);
            if (choice->changed) choice->changed(choice->value());
        });
    }
    void draw() override {
        fl_color(tile); fl_rounded_rectf(x(),y(),w(),h(),8);
        fl_color(Fl::focus()==this ? accent : edge); fl_rounded_rect(x(),y(),w(),h(),8);
        fl_color(ink); fl_font(FL_HELVETICA,14);
        if (text()) fl_draw(text(),x()+11,y(),w()-38,h(),FL_ALIGN_LEFT|FL_ALIGN_CLIP|FL_ALIGN_INSIDE);
        int a=x()+w()-18,b=y()+h()/2;
        fl_color(accent); fl_line(a-4,b-2,a,b+2,a+4,b-2);
    }
};

// Decode into FLTK pixels once so native DPI scaling and offscreen drawing
// use exactly the same image. Streams belong to the caller of reset().
class Art final : public Fl_Widget {
    std::vector<uchar> rgba_;
    Fl_Color backdrop_;
    void draw() override {
        // Transparent pixels (and a failed decode) must erase the last choice.
        fl_color(backdrop_);
        fl_rectf(x(),y(),w(),h());
        if (rgba_.empty()) return;
        Fl_RGB_Image image(rgba_.data(),w(),h(),4);
        image.draw(x(),y());
    }
public:
    Art(int x,int y,int side,Fl_Color backdrop=well) : Fl_Widget(x,y,side,side), backdrop_(backdrop) {}
    void reset(IStream *stream) {
        rgba_.clear();
        if (stream) {
            Gdiplus::GdiplusStartupInput startup;
            ULONG_PTR token{};
            if (Gdiplus::GdiplusStartup(&token,&startup,nullptr)==Gdiplus::Ok) {
                {
                    Gdiplus::Bitmap source(stream);
                    if (source.GetLastStatus()==Gdiplus::Ok && source.GetWidth() && source.GetHeight()) {
                        rgba_.resize(w()*h()*4);
                        Gdiplus::Bitmap canvas(w(),h(),w()*4,PixelFormat32bppARGB,rgba_.data());
                        Gdiplus::Graphics graphics(&canvas);
                        graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                        const double scale=std::min(double(w())/source.GetWidth(),double(h())/source.GetHeight());
                        int a=int(source.GetWidth()*scale), b=int(source.GetHeight()*scale);
                        graphics.DrawImage(&source,(w()-a)/2,(h()-b)/2,a,b);
                        graphics.Flush(Gdiplus::FlushIntentionSync);
                    }
                }
                Gdiplus::GdiplusShutdown(token);
            }
            stream->Release();
            for (size_t i=0;i<rgba_.size();i+=4) std::swap(rgba_[i],rgba_[i+2]);
        }
        redraw();
    }
};

IStream *avatarStream(const InsiderPanel &ic,const std::string &avatar) {
    if (ic.avatars.empty()) return nullptr;
    auto it=std::find_if(ic.avatars.begin(),ic.avatars.end(),[&](const auto &row){return row.name==avatar;});
    return detail::openInsiderAvatarStream(GetModuleHandleW(nullptr),it==ic.avatars.end()?ic.avatars.front():*it);
}
void center(Fl_Widget *widget) {
    widget->align(FL_ALIGN_CENTER|FL_ALIGN_INSIDE|FL_ALIGN_CLIP|FL_ALIGN_WRAP);
}
std::string field(const json::Value &entry,const char *key) {
    return achievements::achievementDisplayText(achievements::text(entry,key));
}
}

void Wizard::icCommit(Insider profiles,bool login) {
    std::wstring error;
    if (!profiles.save(preferences_,error)) { fail(error); return; }
    if (!login && players_.size()==1 && profiles.enabled)
        players_.begin()->second.signalIc(PlayerProcess::IcCommand::Activate);
    if (login && (players_.size()!=1 || !players_.begin()->second.signalIc(PlayerProcess::IcCommand::Login))) {
        fail(strings::icLoginError); return;
    }
    go(Page::IC);
}

void Wizard::insider() {
    std::wstring error;
    if (!ic_.open(preferences_,host_.tables,games_,selection_,error)) {
        title(strings::icTitle,utf8(error));
        button(left,footer,130,strings::icRefresh,[this]{go(Page::IC);});
        return;
    }
    if (page_==Page::ICNew || page_==Page::ICEdit) { icEditor(page_==Page::ICNew); return; }
    if (page_==Page::ICOptions) { icOptions(); return; }
    if (page_==Page::ICRecover) { icRecover(); return; }
    auto &store=ic_.profiles.store;
    const auto *player=store.find(ic_.selected);
    const bool active=player && store.activePlayerId()==ic_.selected;
    std::vector<std::string> names, games;
    int index=0, game=0;
    for (const auto &p : store.players()) {
        if (p.text("id")==ic_.selected) index=static_cast<int>(names.size());
        names.push_back(ic::identityOf(p).name+(p.text("id")==store.activePlayerId()?strings::icActiveSuffix:""));
    }
    for (const auto &[name,id] : ic_.titles) {
        if (id==ic_.family) game=static_cast<int>(games.size());
        games.push_back(name.empty()?id:name);
    }
    if (player) (new Art(left,78,38,paper))->reset(avatarStream(ic_,ic::identityOf(*player).avatar));
    else names.push_back(strings::icNoPlayer);
    auto *people=new Choice(left+46,79,251,names,index);
    if (!player) people->deactivate();
    people->changed=[this](int i){
        ic_.selected=ic_.profiles.store.players().at(i).text("id"); go(Page::IC);
    };
    button(right-443,78,67,strings::icEdit,player?Click([this]{go(Page::ICEdit);}):Click{},Style::Quiet);
    button(right-369,78,118,strings::icNew,[this]{go(Page::ICNew);},Style::Plain,Symbol::Plus);
    Click activate, login;
    if (player && !active) activate=[this]{
        auto next=ic_.profiles; next.store.setActivePlayer(ic_.selected); icCommit(std::move(next));
    };
    if (player && players_.size()==1 && ic_.profiles.enabled) login=[this]{
        auto next=ic_.profiles; next.store.setActivePlayer(ic_.selected); icCommit(std::move(next),true);
    };
    button(right-244,78,125,active?strings::icActive:strings::icActivate,std::move(activate),Style::Quiet,
           active?Symbol::Check:Symbol::Blank);
    button(right-112,78,112,strings::icLogin,std::move(login),Style::Primary,Symbol::Play);
    text(left,123,content,19,!player?strings::icFirst:ic_.profiles.enabled?strings::icLive:strings::icOffline,13,muted);
    rule(left,153,content);
    (new Choice(left,168,272,games,game))->changed=[this](int i){
        ic_.family=ic_.titles.at(i).second; ic_.award=-1; go(Page::IC);
    };
    (new Choice(303,168,178,{strings::icAll,strings::icEarned,strings::icUnearned},ic_.filter))->changed=[this](int i){
        ic_.filter=i; ic_.award=-1; go(Page::IC);
    };
    const auto &entries=ic_.game.document.find("achievements")->array();
    const auto earned=std::count_if(entries.begin(),entries.end(),[this](const auto &entry){return ic_.earned(entry);});
    auto *summary=text(488,168,right-488,36,std::to_string(earned)+strings::icOf+std::to_string(entries.size())+
        strings::icCount,15,lime,true);
    summary->align(FL_ALIGN_INSIDE|FL_ALIGN_RIGHT);
    panel(left,216,311,218);
    panel(343,216,right-343,218);
    const auto visible=ic_.visible();
    struct AwardsList final : Fl_Hold_Browser {
        using Fl_Hold_Browser::Fl_Hold_Browser;
        std::function<void()> render;
    };
    auto *list=new AwardsList(left+6,222,299,206);
    list->format_char(0); list->box(FL_FLAT_BOX); list->color(well); list->selection_color(selected);
    list->textcolor(ink); list->textsize(14); list->linespacing(15);
    list->has_scrollbar(Fl_Browser_::VERTICAL); list->scrollbar_size(10);
    list->scrollbar.color(well); list->scrollbar.selection_color(edge);
    for (int i : visible) {
        const auto &entry=entries.at(i);
        list->add(((ic_.earned(entry)?strings::icEarnedMark:"      ")+field(entry,"title")).c_str());
    }
    auto *badge=new Art((343+right-66)/2,227,66);
    auto *name=text(355,295,right-367,43,"",16,ink,true,true);
    auto *status=text(355,339,right-367,35,"",13,accent,false,true);
    auto *description=text(355,375,right-367,53,"",13,muted,false,true);
    for (auto *w : {name,status,description}) center(w);
    list->render=[this,list,visible,badge,name,status,description] {
        if (list->value()<1 || static_cast<size_t>(list->value())>visible.size()) return;
        auto &model=ic_;
        model.award=visible[list->value()-1];
        const auto &entry=model.game.document.find("achievements")->array().at(model.award);
        std::string png;
        badge->reset(model.library.imageBytes(model.game,model.award,&png)?
            SHCreateMemStream(reinterpret_cast<const BYTE *>(png.data()),static_cast<UINT>(png.size())):nullptr);
        const auto found=model.progress.awards.find(achievements::text(entry,"key"));
        const bool won=model.earned(entry);
        const auto *enabled=entry.find("enabled");
        const bool tracked=model.progress.progressLoaded &&
            (!enabled || enabled->boolean() || found!=model.progress.awards.end());
        std::string label=won?strings::icEarned:tracked?strings::icUnearned:strings::icUntracked;
        if (const auto *points=entry.find("points")) label+=strings::icPointsSeparator+points->numberToken()+strings::icPoints;
        if (won && found!=model.progress.awards.end()) label+="  "+utf8(recordedTimeText(found->second.earnedUnix));
        name->copy_label(field(entry,"title").c_str());
        if (model.progress.failed) label=utf8(model.progress.progressMessage);
        status->labelcolor(model.progress.failed?amber:won?lime:accent); status->copy_label(label.c_str());
        description->copy_label(field(entry,"description").c_str());
        description->copy_tooltip(description->label());
        screen_->redraw();
    };
    list->callback([](Fl_Widget *w,void *){static_cast<AwardsList *>(w)->render();});
    if (visible.empty()) name->copy_label(strings::icNone);
    else {
        const auto item=std::find(visible.begin(),visible.end(),ic_.award);
        list->value(item==visible.end()?1:static_cast<int>(item-visible.begin()+1));
        list->middleline(list->value()); list->render();
    }
    if (visible.empty() && ic_.progress.failed) {
        status->labelcolor(amber); status->copy_label(utf8(ic_.progress.progressMessage).c_str());
    }
    button(left,footer,116,strings::icOptions,[this]{go(Page::ICOptions);},Style::Quiet);
    button(148,footer,122,strings::icRefresh,[this]{go(Page::IC);},Style::Quiet,Symbol::Retry);
    if (players_.size()==1 && ic_.profiles.enabled)
        button(281,footer,124,strings::icMonitor,[this]{
            if (players_.size()!=1 || !players_.begin()->second.signalIc(PlayerProcess::IcCommand::Monitor)) fail(strings::icLoginError);
        },Style::Quiet);
    button(right-190,footer,190,strings::icBadges,ic_.cache.empty()?Click{}:Click([this]{icArtwork(false);}),
           Style::Plain,Symbol::Download);
}

void Wizard::icEditor(bool create) {
    const auto id=create?std::string{}:ic_.selected;
    const auto *player=ic_.profiles.store.find(id);
    const auto identity=player?ic::identityOf(*player):ic::Identity{};
    title(create?strings::icNew:strings::icEditTitle,create?strings::icNewHint:strings::icImportHint);
    panel(left,body,content,203);
    text(40,167,298,20,strings::icName,13,muted);
    auto *name=input(40,191,294,identity.name);
    text(347,167,101,20,strings::icInitials,13,muted);
    auto *initials=input(347,191,101,player?player->text("initials"):"");
    initials->maximum_size(3);
    text(40,243,250,20,strings::icAvatar,13,muted);
    int current=0;
    std::vector<std::string> avatars;
    for (const auto &item : ic_.avatars) {
        if (item.name==identity.avatar) current=static_cast<int>(avatars.size());
        avatars.push_back(item.name);
    }
    if (!create && (avatars.empty() || avatars[current]!=identity.avatar)) {
        current=static_cast<int>(avatars.size()); avatars.push_back(identity.avatar.empty()?strings::icDefault:identity.avatar);
    }
    auto *avatar=new Choice(40,267,241,avatars,current);
    auto *preview=new Art((448+right-130)/2,187,130);
    avatar->changed=[this,preview,avatars](int i){preview->reset(avatarStream(ic_,avatars.at(i)));};
    if (!avatars.empty()) avatar->changed(current);
    text(296,243,165,20,strings::icColor,13,muted);
    auto *color=input(296,267,152,identity.color);
    color->maximum_size(6);
    if (create) button(40,309,155,strings::icChooseColor,[this,color]{
        COLORREF custom[16]{};
        CHOOSECOLORW dialog{};
        dialog.lStructSize=sizeof(dialog);
        dialog.hwndOwner=fl_xid(this);
        dialog.lpCustColors=custom;
        dialog.Flags=CC_FULLOPEN|CC_RGBINIT;
        dialog.rgbResult=RGB(138,94,205);
        if (ChooseColorW(&dialog)) {
            char hex[7]{};
            std::snprintf(hex,sizeof(hex),"%02X%02X%02X",GetRValue(dialog.rgbResult),
                          GetGValue(dialog.rgbResult),GetBValue(dialog.rgbResult));
            color->value(hex);
        }
    },Style::Quiet);
    if (!create) {
        color->deactivate();
        text(40,315,400,24,strings::icCode+identity.loginCode,14,accent,true);
        text(left,368,content,30,strings::icIdentity+identity.uuid,13,muted);
        button(253,footer,183,strings::icRegenerate,[this,id]{
            if (!players_.empty()) { fail(strings::icStop); return; }
            if (!confirmPrompt(strings::icNewIdWarning,strings::icRegenerate,true)) return;
            auto next=ic_.profiles;
            ic::LocalIdentity fresh;
            std::wstring error;
            if (!ic::generateLocalIdentity(&fresh,&error)) { fail(error);return; }
            auto *row=next.store.find(id);
            row->setText("user_uuid",fresh.userUuid);
            row->setText("code",fresh.loginCode);
            icCommit(std::move(next));
        },Style::Quiet);
        button(130,footer,115,strings::icRemove,[this,id]{
            if (!players_.empty()) { fail(strings::icStop); return; }
            if (!confirmPrompt(strings::icConfirmRemove,strings::icRemove,true)) return;
            auto next=ic_.profiles;
            if (next.store.remove(id)) {
                if (next.store.players().empty()) next.enabled=false;
                icCommit(std::move(next));
            }
        },Style::Stop);
    }
    back(Page::IC);
    button(right-155,footer,155,strings::icSave,[this,id,name,initials,avatar,avatars,color]{
        auto next=ic_.profiles;
        auto key=id;
        std::wstring error;
        if (!next.edit(key,name->value(),initials->value(),avatar->value()<0 || static_cast<size_t>(avatar->value())>=ic_.avatars.size()?
                       (id.empty()?"":next.store.find(id)->text("avatar")):avatars.at(avatar->value()),
                       color->value(),error)) { showAlert(utf8(error)); return; }
        ic_.selected=key;
        icCommit(std::move(next));
    },Style::Primary,Symbol::Check);
}

void Wizard::icOptions() {
    title(strings::icTitle,strings::icImportHint);
    auto *enabled=new Fl_Check_Button(left,body,content,36,strings::icEnabled);
    enabled->labelcolor(ink); enabled->selection_color(lime); enabled->color(tile);
    enabled->value(ic_.profiles.enabled);
    text(left,205,content,22,strings::icScanner,14,ink,true);
    auto *port=input(left,234,133,ic_.profiles.scanner);
    port->maximum_size(6);
    text(172,232,520,42,strings::icScannerHint,13,muted,false,true);
    rule(left,293,content);
    Click gallery, folder;
    if (!ic_.cache.empty()) gallery=[this]{icArtwork(true);};
    if (selection_<games_.size()) folder=[this]{openFolder(games_.at(selection_).folder/"kiki");};
    button(left,313,192,strings::icGallery,std::move(gallery),Style::Plain,Symbol::Download);
    button(225,313,192,strings::icRecover,[this]{
        auto root=choose(strings::icChooseFolder,true);
        if (root.empty()) return;
        start(strings::icRecover,Page::ICRecover,[this,root](Task &task,std::wstring &error){
            auto scan=ic::recovery::scan(root,task.cancelled);
            if (!scan.error.empty()) {error=scan.error;return false;}
            if (scan.candidates.empty()) {error=strings::icNoSaves;return false;}
            recoveries_=std::move(scan.candidates);
            return true;
        });
    },Style::Plain,Symbol::Folder);
    button(428,313,185,strings::icFolder,std::move(folder),Style::Quiet,Symbol::Folder);
    button(left,367,192,strings::icProfiles,[this]{
        ShellExecuteW(nullptr,L"open",preferences_.c_str(),nullptr,nullptr,SW_SHOWNORMAL);
    },Style::Quiet,Symbol::File);
    if (ic_.cache.empty()) text(225,367,480,38,strings::icAssetsHint,13,muted);
    back(Page::IC);
    button(right-162,footer,162,strings::icApply,[this,enabled,port]{
        if (!players_.empty()) { fail(strings::icStop); return; }
        auto next=ic_.profiles;
        next.enabled=enabled->value(); next.scanner=port->value();
        std::transform(next.scanner.begin(),next.scanner.end(),next.scanner.begin(),
                       [](unsigned char c){return std::toupper(c);});
        icCommit(std::move(next));
    },Style::Primary,Symbol::Check);
}

void Wizard::icArtwork(bool avatars) {
    using namespace insider_artwork;
    const auto request=insider_artwork::Request{avatars?Kind::Avatars:Kind::Badges,avatars?"":ic_.family};
    start(avatars?strings::icGallery:strings::icBadges,Page::IC,
        [root=ic_.cache,request](Task &task,std::wstring &error){
            auto result=download(root,request,[&](const auto &message,unsigned percent){
                return task.report(percent,message);
            });
            error=result.cancelled?strings::cancelled:result.message;
            if (!result.complete() && error.empty()) error=strings::icArtworkError;
            return result.complete();
        });
}

void Wizard::icRecover() {
    title(strings::icSaved,strings::icImportHint);
    std::vector<std::string> items;
    for (const auto &candidate : recoveries_) items.push_back(candidate.name+"   "+candidate.uuid);
    auto *choice=new Choice(left,body,content,items,0);
    text(left,210,content,20,strings::icName,13,muted);
    auto *name=input(left,236,310,recoveries_.front().name);
    choice->changed=[this,name](int i){name->value(recoveries_.at(i).name.c_str());};
    back(Page::ICOptions);
    button(right-130,footer,130,strings::icRestore,[this,choice,name]{
        if (!players_.empty()) { fail(strings::icStop); return; }
        const auto &candidate=recoveries_.at(choice->value());
        std::wstring error;
        Staging scratch;
        if (!scratch.begin(fs::temp_directory_path(),error)) { fail(error);return; }
        auto next=ic_.profiles;
        const auto file=scratch.path()/"players.json";
        if (!next.store.save(file.wstring(),&error) ||
            !ic::recovery::restore(candidate,file,name->value(),nullptr,&error) ||
            !next.store.load(file.wstring(),&error)) { fail(error);return; }
        ic_.selected=next.store.activePlayerId();
        next.enabled=true;
        icCommit(std::move(next));
    },Style::Primary);
}
} // namespace kiki::lite::ui
