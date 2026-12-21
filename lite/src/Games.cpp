#include "Wizard.h"
#include "Widgets.h"
#include "Preferences.h"
#include "Strings.h"
#include "platform/ImportFile.h"
#include <FL/Fl.H>
#include <FL/Fl_Hold_Browser.H>
#include <FL/fl_draw.H>
#include "RomPlayer.h"

namespace kiki::lite::ui {
void Wizard::gameTip() {
    text(left,350,content,21,strings::tips,14,ink,true);
    notice(379,strings::playTip);
}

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

static std::string gameTitle(const Table &game) {
    return game.vpx.empty() ? game.gameId() : showPath(game.folder.filename());
}

void Wizard::games() {
    const bool choosing = page_ == Page::Versions;
    const auto &entries = choosing ? candidates_ : games_;
    if (choosing) title(strings::pickVersion,strings::pickVersionHint);
    else title(strings::games,strings::gamesIntro);
    if (entries.empty()) {
        panel(left,body,content,72);
        item(left,body+1,content,Symbol::Card,strings::noGames,strings::noGamesHint);
    } else {
        panel(left,body,content,183);
        auto *list = new Fl_Hold_Browser(left+10,body+9,content-20,165);
        static const int columns[] = {483,0}, choices[] = {289,0};
        list->column_widths(choosing ? choices : columns);
        list->format_char(0);
        list->box(FL_FLAT_BOX);
        list->color(well);
        list->textcolor(ink);
        list->selection_color(selected);
        list->textsize(15);
        fl_font(list->textfont(),list->textsize());
        list->linespacing(std::max(1,41-fl_height()));
        list->has_scrollbar(Fl_Browser_::VERTICAL);
        list->scrollbar_size(12);
        list->scrollbar.color(well);
        list->scrollbar.selection_color(edge);
        for (const auto &entry : entries) {
            const auto version = entry.profile.substr(entry.profile.find('/')+1);
            const auto row = choosing ? entry.profile + "\t" + showPath(entry.rom.filename())
                                      : gameTitle(entry) + "\t" + version;
            list->add(("  " + row).c_str());
        }
        list->value(choosing ? 0 : static_cast<int>(selection_+1));
        if (!choosing) list->middleline(list->value());
        list->when(FL_WHEN_RELEASE_ALWAYS | FL_WHEN_ENTER_KEY);
        list->callback([](Fl_Widget *w,void *data) {
            auto &self = *static_cast<Wizard *>(data);
            const int row = static_cast<Fl_Hold_Browser *>(w)->value();
            if (row < 1) return;
            if (self.page_ == Page::Versions) {
                if (static_cast<std::size_t>(row) <= self.candidates_.size())
                    self.linkGame(self.candidates_[row-1]);
                return;
            }
            if (static_cast<std::size_t>(row) > self.games_.size()) return;
            self.selection_ = row-1;
            self.go(Page::Game);
        },this);
    }
    if (choosing) back(Page::Sources);
    else gameTip();
}

void Wizard::watchPlayers(void *data) {
    auto &self = *static_cast<Wizard *>(data);
    bool refresh = false;
    for (auto it=self.players_.begin(); it!=self.players_.end();) {
        if (it->second.running()) { ++it; continue; }
        if (self.page_ == Page::Game && self.games_.at(self.selection_).gameId() == it->first)
            refresh = true;
        if (self.page_ == Page::IC) refresh = true;
        it = self.players_.erase(it);
    }
    if (refresh && self.page_ == Page::Game) self.go(Page::Game);
#ifdef _WIN32
    if (self.page_ == Page::IC && refresh) self.go(Page::IC);
    if (self.players_.empty() && self.page_ == Page::Actions) self.go(Page::Actions);
#endif
    if (!self.players_.empty()) Fl::repeat_timeout(.15,watchPlayers,data);
}

void Wizard::game() {
    const auto &entry = games_.at(selection_);
    title(gameTitle(entry),entry.profile);
    panel(left,body,content,143);
    std::error_code ec;
    const bool zip = entry.binary.empty();
    const bool rom = zip ? fs::is_regular_file(entry.rom,ec) : fs::is_directory(entry.rom,ec);
    const bool table = !entry.vpx.empty() && fs::is_regular_file(entry.vpx,ec);
    item(left,body+1,content,rom ? (zip ? Symbol::Archive : Symbol::Folder) : Symbol::Error,
         rom ? strings::rom : strings::missing,showPath(entry.rom),rom ? accent : amber);
    rule(left+1,body+71,content-2);
    if (entry.vpx.empty())
        item(left,body+72,content,Symbol::File,strings::table,strings::noTable,muted);
    else
        item(left,body+72,content,table ? Symbol::File : Symbol::Error,
             table ? strings::table : strings::missing,showPath(entry.vpx),table ? accent : amber);
    Click run;
    const bool saved = gameSaved_ || selection_ != 0;
    const auto key = entry.gameId();
    const bool testing = players_.contains(key);
    if (testing) {
        if (!players_.at(key).stopping()) run = [this,key] {
            if (!players_.at(key).stop()) fail(strings::stopFailed);
            else go(Page::Game);
        };
    } else if (rom && host_.hasKiki && saved) {
        run = [this,key] {
            if (!players_[key].start(games_.at(selection_))) {
                players_.erase(key);
                fail(strings::launchFailed);
                return;
            }
            if (players_.size() == 1) Fl::add_timeout(.15,watchPlayers,this);
            go(Page::Game);
        };
    } else if (!saved || !host_.hasKiki)
        text(left,304,content,38,!saved ? strings::gameSaveWarning : strings::needPlugin,13,amber,false,true);
    gameTip();
    back(Page::Games);
    if (testing) button(right-150,footer,150,strings::stopTest,std::move(run),Style::Stop);
    else button(right-150,footer,150,strings::testRom,std::move(run),Style::Primary,Symbol::Next);
}
} // namespace kiki::lite::ui
