#include "Wizard.h"
#include "GameStatus.h"
#include "Widgets.h"
#include "Preferences.h"
#include "Strings.h"
#include "platform/ImportFile.h"
#include "modules/game_import/archive/rom_set/RomSet.h"
#include <kiki/kiki_rom_profiles.h>
#include <FL/Fl.H>
#include <FL/Fl_Choice.H>
#include <FL/Fl_Hold_Browser.H>
#include <FL/fl_draw.H>
#include <algorithm>

namespace kiki::lite::ui {
void Wizard::linkGame(const Table &game) {
    if (!rememberGame(preferences_,game)) {
        previous_ = Page::Sources;
        problem_ = strings::linkFailed;
        go(Page::Error);
        return;
    }
    gameSaved_ = true;
    games_ = savedGames(preferences_);
    selection_ = 0;
    candidates_.clear();
    go(Page::Game);
}

namespace {
constexpr int listWidth = 306, detailX = left+listWidth+12, detailWidth = right-detailX;
constexpr int paneHeight = 282;

std::string gameTitle(const Table &game) {
    if (!game.vpx.empty() && !game.folder.filename().empty()) return showPath(game.folder.filename());
    auto title = game.gameId();
    std::replace(title.begin(),title.end(),'_',' ');
    return title;
}

// Preserve the beginning of a title. Drop the publisher and year first
// when a table folder name is too wide for the current font.
std::string fitTitle(std::string name,int pixels) {
    if (fl_width(name.c_str()) <= pixels) return name;
    const auto suffix = name.rfind(" (Stern ");
    if (suffix != std::string::npos && name.back() == ')') name.resize(suffix);
    if (fl_width(name.c_str()) <= pixels) return name;
    const auto available = pixels - fl_width(strings::ellipsis);
    while (!name.empty() && fl_width(name.c_str()) > available) {
        auto end = name.size()-1;
        while (end && (static_cast<unsigned char>(name[end]) & 0xc0) == 0x80) --end;
        name.resize(end);
    }
    return name + strings::ellipsis;
}

void fileRow(int x,int y,int w,Symbol icon,const char *label,const fs::path &path,Fl_Color color) {
    symbol(x+14,y+17,icon,color);
    text(x+62,y+12,w-76,22,label,15,ink,true);
    text(x+62,y+36,w-76,22,showPath(path.filename()),13,muted)->copy_tooltip(showPath(path).c_str());
}

void styleList(Fl_Hold_Browser &list) {
    list.format_char(0);
    list.box(FL_FLAT_BOX);
    list.color(well);
    list.textcolor(ink);
    list.selection_color(selected);
    list.textsize(15);
    list.has_scrollbar(Fl_Browser_::VERTICAL);
    list.scrollbar_size(12);
    list.scrollbar.color(well);
    list.scrollbar.selection_color(edge);
}
} // namespace

void Wizard::versions() {
    title(strings::pickVersion,strings::pickVersionHint);
    panel(left,body,content,183);
    auto *list = new Fl_Hold_Browser(left+10,body+9,content-20,165);
    static const int columns[] = {289,0};
    list->column_widths(columns);
    styleList(*list);
    fl_font(list->textfont(),list->textsize());
    list->linespacing(std::max(1,41-fl_height()));
    for (const auto &entry : candidates_)
        list->add(("  "+entry.profile+"\t"+showPath(entry.rom.filename())).c_str());
    back(Page::Sources);
    // Browsing versions must not replace the saved game.
    auto *link = button(right-158,footer,158,strings::linkVersion,[this,list] {
        const auto row = static_cast<std::size_t>(list->value());
        if (row && row <= candidates_.size()) linkGame(candidates_[row-1]);
    },Style::Primary,Symbol::Next);
    if (list->size()) list->value(1);
    else link->deactivate();
    list->when(FL_WHEN_CHANGED);
    list->callback([](Fl_Widget *w,void *data) {
        auto *action = static_cast<Fl_Button *>(data);
        if (static_cast<Fl_Hold_Browser *>(w)->value()) action->activate();
        else action->deactivate();
    },link);
    list->take_focus();
}

// Keep the browser and buttons alive while the selection or player changes.
// This preserves the scroll position, keyboard focus and resized layout.
class Wizard::GameView final : public Fl_Hold_Browser {
    Wizard &owner_;
    Fl_Group *details_;
    Fl_Button *folder_, *primary_, *stop_;
    RomAction action_ = RomAction::Run;

    int item_height(void *) const override { return 53; }
    void item_draw(void *row,int x,int y,int w,int h) const override {
        const auto &game = owner_.games_.at(lineno(row)-1);
        const auto player = owner_.players_.find(game.gameId());
        const bool active = player != owner_.players_.end();
        std::string detail = strings::actionsVersion + game.profile.substr(game.profile.find('/')+1);
        if (active) detail += std::string(strings::buildSeparator) +
            (player->second.stopping() ? strings::romStopping : strings::romRunning);
        if (item_selected(row)) {
            fl_color(accent);
            fl_rectf(x,y+6,3,h-12);
        }
        constexpr auto align = FL_ALIGN_LEFT | FL_ALIGN_INSIDE | FL_ALIGN_CLIP;
        fl_font(FL_HELVETICA_BOLD,16);
        fl_color(ink);
        const auto title = fitTitle(item_text(row),w-23);
        fl_draw(title.c_str(),x+13,y+5,w-23,23,align,nullptr,0);
        fl_font(FL_HELVETICA,14);
        fl_color(active ? lime : muted);
        fl_draw(detail.c_str(),x+13,y+27,w-23,20,align,nullptr,0);
    }

    void profilePicker(const Table &game, int x, int y, int w) {
        const spike2::RomAssociation association(game.rom);
        const auto &ids = native::rom_set::spike2ProfileIds();
        auto *choice = new Fl_Choice(x, y, w, 26);
        choice->box(FL_FLAT_BOX);
        choice->color(well);
        choice->textcolor(accent);
        choice->textsize(13);
        choice->tooltip(strings::romProfile);
        const auto add = [choice](std::string label) {
            // Slash separates submenus in FLTK.
            std::replace(label.begin(), label.end(), '/', ' ');
            choice->add(label.c_str());
        };
        add(std::string(strings::automaticProfile) + " (" +
            (association.detected.empty() ? game.profile : association.detected) + ")");
        for (const auto &id : ids) add(id);
        const auto selected = std::find(ids.begin(), ids.end(), association.selected);
        choice->value(selected == ids.end() ? 0 : 1 + static_cast<int>(selected - ids.begin()));
        choice->callback([](Fl_Widget *widget, void *data) {
            const int index = static_cast<Fl_Choice *>(widget)->value();
            if (index < 0) return;
            auto &view = *static_cast<GameView *>(data);
            const auto &game = view.owner_.games_.at(view.owner_.selection_);
            const auto id = index ? native::rom_set::spike2ProfileIds().at(index-1) : std::string{};
            if (!spike2::RomAssociation(game.rom).choose(id))
                view.owner_.fail(strings::profileSaveFailed);
        }, this);
    }

    void perform() {
        if (action_ == RomAction::Setup) { owner_.go(Page::Home); return; }
        const auto &game = owner_.games_.at(owner_.selection_);
        if (action_ == RomAction::Link) {
            owner_.chooseGame(game.binary.empty() ? GameSource::RomZip : GameSource::RomFolder);
            return;
        }
        const auto key = game.gameId();
        if (action_ == RomAction::Stop) {
            if (!owner_.players_.at(key).stop()) { owner_.fail(strings::stopFailed); return; }
        } else if (action_ == RomAction::Run) {
            if (!owner_.players_[key].start(game)) {
                owner_.players_.erase(key);
                owner_.fail(strings::launchFailed);
                return;
            }
            if (owner_.players_.size() == 1) Fl::add_timeout(.15,watchPlayers,&owner_);
        }
        refresh();
    }

public:
    explicit GameView(Wizard &owner)
        : Fl_Hold_Browser(left+8,body+8,listWidth-16,paneHeight-16), owner_(owner) {
        styleList(*this);
        for (const auto &game : owner_.games_) add(gameTitle(game).c_str());
        value(static_cast<int>(owner_.selection_+1));
        topline(std::max(1,value()-2));
        when(FL_WHEN_CHANGED);
        callback([](Fl_Widget *w,void *) {
            auto &list = *static_cast<GameView *>(w);
            const int row = list.value();
            if (!row) {
                list.value(static_cast<int>(list.owner_.selection_+1));
                return;
            }
            list.owner_.selection_ = row-1;
            list.refresh();
        });
        panel(detailX,body,detailWidth,paneHeight);
        details_ = new Fl_Group(detailX+1,body+1,detailWidth-2,paneHeight-2);
        details_->end();
        folder_ = button(right-364,footer,188,strings::openGameFolder,[this] {
            const auto &folder = owner_.games_.at(owner_.selection_).folder;
            if (!openFolder(folder)) owner_.fail(strings::openGameManually + native::io::name(folder));
        },Style::Plain,Symbol::Folder);
        primary_ = button(right-164,footer,164,strings::testRom,[this]{perform();},Style::RunRom,Symbol::Play);
        stop_ = button(right-164,footer,164,strings::stopTest,[this]{perform();},Style::Stop);
        refresh();
    }

    void refresh() {
        const auto &game = owner_.games_.at(owner_.selection_);
        const auto player = owner_.players_.find(game.gameId());
        const bool running = player != owner_.players_.end();
        const bool zip = game.binary.empty();
        std::error_code ec;
        const bool rom = romPresent(game);
        const GameStatus state{owner_.saved_,owner_.gameSaved_ || owner_.selection_ != 0,
            !romPlugins(owner_.host_).empty(),rom,running,running && player->second.stopping(),tableKind(game.vpx)};
        action_ = state.action();

        const int x = details_->x(), y = details_->y(), w = details_->w();
        auto *previous = Fl_Group::current();
        details_->clear();
        details_->begin();
        const auto name = gameTitle(game);
        fl_font(FL_HELVETICA_BOLD,18);
        ui::text(x+16,y+9,w-32,29,fitTitle(name,w-32),18,ink,true)->copy_tooltip(name.c_str());
        if (rom && zip && game.platform == "spike2")
            profilePicker(game,x+16,y+37,w-32);
        else
            ui::text(x+16,y+38,w-32,22,game.profile,13,accent)->copy_tooltip(game.profile.c_str());
        rule(x,y+68,w);
        const auto romLabel = state.stopping ? strings::romStopping : running ? strings::romRunning :
                              rom ? strings::romFound : strings::romMissing;
        fileRow(x,y+69,w,running ? Symbol::Play : !rom ? Symbol::Error : zip ? Symbol::Archive : Symbol::Folder,
                romLabel,game.rom,running || rom ? lime : amber);
        rule(x,y+139,w);
        const bool missing = state.table == VpxTable::Missing;
        if (game.vpx.empty())
            item(x,y+140,w,Symbol::File,strings::noTable,strings::optionalTable,muted);
        else
            fileRow(x,y+140,w,missing ? Symbol::Error : Symbol::File,
                    missing ? strings::tableMissing : state.table == VpxTable::Example ?
                        strings::exampleTable : strings::table,game.vpx,missing ? amber : accent);
        rule(x,y+210,w);
        const bool warning = action_ == RomAction::Link || action_ == RomAction::Setup || missing;
        ui::text(x+16,y+214,w-32,62,state.hint(),13,warning ? amber : muted,false,true);
        Fl_Group::current(previous);

        folder_->copy_label(game.vpx.empty() ? strings::openGameFolder : strings::openTableFolder);
        folder_->copy_tooltip(showPath(game.folder).c_str());
        if (fs::is_directory(game.folder,ec)) folder_->show();
        else folder_->hide();
        if (running) {
            primary_->hide();
            stop_->show();
            stop_->copy_label(state.stopping ? strings::romStopping : strings::stopTest);
            if (state.stopping) stop_->deactivate();
            else stop_->activate();
        } else {
            stop_->hide();
            primary_->labelcolor(action_ == RomAction::Run ? lime : amber);
            primary_->copy_label(action_ == RomAction::Setup ? strings::openSetup :
                action_ == RomAction::Link ? (zip ? strings::chooseRomZip : strings::chooseFolder) : strings::testRom);
            primary_->show();
        }
        owner_.screen_->redraw();
    }
};

void Wizard::games() {
    text(left,83,content-178,27,strings::gameLibrary,21,ink,true);
    text(left,112,content-178,22,strings::gamesIntro,14,muted);
    auto *add = button(right-160,86,160,strings::addGame,[this]{go(Page::Sources);},Style::AddGame,Symbol::Plus);
    add->size(add->w(),44);
    if (games_.empty()) {
        panel(left,body,content,72);
        item(left,body+1,content,Symbol::Card,strings::noGames,strings::noGamesHint);
        if (!saved_ || romPlugins(host_).empty()) {
            notice(body+90,saved_ ? strings::needPlugin : strings::settingsWarning,Symbol::Error,amber);
            button(right-154,footer,154,strings::openSetup,[this]{go(Page::Home);},Style::Primary,Symbol::Next);
        }
        return;
    }
    panel(left,body,listWidth,paneHeight);
    gameView_ = new GameView(*this);
    gameView_->take_focus();
}

void Wizard::watchPlayers(void *data) {
    auto &self = *static_cast<Wizard *>(data);
    bool refresh = false;
    for (auto it=self.players_.begin(); it!=self.players_.end();) {
        if (it->second.running()) { ++it; continue; }
        refresh = true;
        it = self.players_.erase(it);
    }
    if (refresh && self.gameView_) self.gameView_->refresh();
    if (!self.players_.empty()) Fl::repeat_timeout(.15,watchPlayers,data);
}
} // namespace kiki::lite::ui
