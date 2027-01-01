#include "Wizard.h"
#include "modules/game_import/images/CardSupport.h"
#include "Strings.h"
#include "Widgets.h"

#include "modules/game_library/stern/SternReleaseCatalog.h"
#include "modules/game_library/inspection/RootInspectionDetail.h"
#include "platform/ImportFile.h"
#include "modules/game_import/archive/rom_set/RomSet.h"
#include "modules/game_import/extraction/RomSetInstallation.h"

#include <FL/Fl.H>
#include <FL/Fl_Hold_Browser.H>
#include <FL/fl_draw.H>
#include <algorithm>
#include <cwctype>

namespace kiki::lite::ui {
using namespace native;

static bool isVpmu(const std::filesystem::path &source) {
    return io::equalCase(io::name(source.extension()), L".zip") &&
           inspect::detail::inspectRomSetRoot(io::name(source), inspect::InspectionDepth::Identity).vpmu;
}

void Wizard::sources() {
    text(left,78,content,38,strings::addGame,28,ink,true);
    rule(left,121,content);
    text(left,129,content,23,strings::chooseSource,17,ink,true);
    text(left,152,content,21,strings::sourcesIntro,15,muted);
    constexpr int first = 180, row = 90;
    constexpr int downloadWidth = content;
    card(left,first,downloadWidth,Symbol::Blank,strings::downloadGame,
         strings::browseStern,[this] {
        search_.clear();
        request_ = {};
        request_.source = Source::Download;
        go(Page::Catalog);
    },Style::FeaturedSource);
    card(left,first+row,half,Symbol::Blank,strings::addTable,strings::addTableHint,
         [this] { chooseGame(GameSource::TableFolder); },Style::SourceCard);
    card(right-half,first+row,half,Symbol::Blank,strings::addRom,strings::addRomHint,
         [this] { chooseGame(GameSource::RomFolder); },Style::SourceCard);
    card(left,first+2*row,half,Symbol::Blank,strings::linkZip,strings::linkZipHint,
         [this] { chooseGame(GameSource::RomZip); },Style::SourceCard);
    card(right-half,first+2*row,half,Symbol::Blank,strings::useCard,
         strings::useCardHint,[this] {
        const auto file = choose(strings::chooseCard,false,
                                 (std::string(strings::cardFilter)+"\t*.{raw,iso,img,zip,RAW,ISO,IMG,ZIP}").c_str());
        if (file.empty()) return;
        request_ = {};
        request_.file = file;
        go(Page::Review);
    },Style::SourceCard);
    back(Page::Home);
}

void Wizard::chooseGame(GameSource kind) {
    const bool folder = kind != GameSource::RomZip;
    const auto title = kind == GameSource::TableFolder ? strings::chooseTableFolder :
                       strings::gameFolder;
    const auto source = setupPicker_(*this,folder ? SetupDialog{title,true}
        : SetupDialog{strings::chooseRomZip,false,strings::romZipFilter,"*.zip"});
    if (source.empty()) return;
    if (!folder && isVpmu(source) &&
        rom_set::systemPath(io::name(source)) == io::name(source)) {
        request_ = {};
        request_.file = source;
        go(Page::Review);
        return;
    }
    start(strings::checkingGame,Page::Versions,[this,source,kind](Task &task,std::wstring &why) {
        candidates_ = findGames(source,task);
        if (kind == GameSource::TableFolder) {
            // Never silently replace a saved table link with a ROM-only entry.
            std::erase_if(candidates_,[](const Table &game) { return game.vpx.empty(); });
            if (candidates_.empty()) why = strings::noLinkedTable;
        } else {
            if (candidates_.empty()) why = strings::noCompatibleGame;
        }
        return !candidates_.empty() && !task.cancelled;
    });
}

void Wizard::selectCard(Fl_Hold_Browser &list) {
    const auto row = static_cast<std::size_t>(list.value());
    const auto *image = row && row <= results_.size() ? results_[row-1] : nullptr;
    if (image) {
        const auto name = utf8(game_download::folderDisplayName(*image));
        selectionName_->copy_label(name.c_str());
        selectionName_->copy_tooltip(name.c_str());
        selectionVersion_->copy_label(utf8(image->version).c_str());
        selectionSize_->copy_label((utf8(game_download::gigabytesText(image->bytes))+strings::gigabytes).c_str());
        if constexpr (card::hasReader)
            selectionKey_->copy_label(image->secure ? strings::required : strings::notNeeded);
        else
            selectionKey_->copy_label(utf8(image->sizeLabel).c_str());
        catalogNext_->activate();
    } else {
        selectionName_->copy_label(strings::noCards);
        selectionName_->tooltip(nullptr);
        for (auto *field : {selectionVersion_,selectionSize_,selectionKey_}) field->copy_label(strings::noSelection);
        catalogNext_->deactivate();
    }
    screen_->redraw();
}

void Wizard::populate(Fl_Hold_Browser &list) {
    list.clear();
    results_.clear();
    const auto query = wide(search_);
    int chosen = 1;
    for (const auto &choice : downloads()) {
        const auto &image = *choice.image;
        const auto label = choice.displayName + L"\t" + image.version;
        const auto search = label + L" " + image.gameId + L" " + image.profileId;
        if (std::search(search.begin(),search.end(),query.begin(),query.end(),
                [](wchar_t a,wchar_t b) { return std::towlower(a) == std::towlower(b); }) == search.end()) continue;
        results_.push_back(&image);
        list.add(utf8(label).c_str());
        if (request_.download == &image) chosen = list.size();
    }
    if (results_.empty()) list.add(strings::differentSearch);
    else { list.value(chosen); list.middleline(chosen); }
    selectCard(list);
}

void Wizard::catalog() {
    title(strings::catalogTitle,strings::catalogIntro);
    constexpr int listWidth = 416, detailX = left+listWidth+12, detailWidth = right-detailX;
    panel(left,body,listWidth,282);
    auto *query = input(left+12,body+12,listWidth-24,search_,true);
    query->tooltip(strings::searchTooltip);
    text(left+15,body+54,294,24,strings::titleEdition,13,muted,true);
    text(left+317,body+54,66,24,strings::version,13,muted,true);
    rule(left+1,body+83,listWidth-2);
    auto *list = new Fl_Hold_Browser(left+11,body+90,listWidth-22,180);
    static const int columns[] = {302,0};
    list->column_widths(columns);
    list->box(FL_FLAT_BOX);
    list->color(well);
    list->textcolor(ink);
    list->selection_color(selected);
    list->textsize(13);
    fl_font(list->textfont(),list->textsize());
    list->linespacing(std::max(1,30-fl_height()));
    list->format_char(0);
    list->has_scrollbar(Fl_Browser_::VERTICAL);
    list->scrollbar_size(12);
    list->scrollbar.color(well);
    list->scrollbar.selection_color(edge);
    list->when(FL_WHEN_CHANGED);
    list->callback([](Fl_Widget *w, void *data) {
        static_cast<Wizard *>(data)->selectCard(*static_cast<Fl_Hold_Browser *>(w));
    },this);
    panel(detailX,body,detailWidth,282,well,edge);
    symbol(detailX+15,body+15,Symbol::Card);
    text(detailX+62,body+17,detailWidth-75,32,strings::selectedCard,14,accent,true);
    selectionName_ = text(detailX+15,body+56,detailWidth-30,80,"",17,ink,true,true);
    const auto field = [](int y, const char *name) {
        rule(detailX+1,y,detailWidth-2);
        text(detailX+15,y+1,96,44,name,13,muted);
        return text(detailX+119,y+1,detailWidth-131,44,"",13,ink,true);
    };
    selectionVersion_ = field(body+141,strings::version);
    selectionSize_ = field(body+187,strings::download);
    selectionKey_ = field(body+233,card::hasReader ? strings::keyFile : strings::cardCapacity);
    query->when(FL_WHEN_CHANGED);
    query->callback([](Fl_Widget *w, void *data) {
        auto &self = *static_cast<Wizard *>(w->window());
        self.search_ = static_cast<Fl_Input *>(w)->value();
        self.populate(*static_cast<Fl_Hold_Browser *>(data));
    },list);
    back(Page::Sources);
    catalogNext_ = button(right-151,footer,151,strings::reviewCard,[this,list] {
        const auto row = static_cast<std::size_t>(list->value());
        if (!row || row > results_.size()) return;
        const auto *image = results_[row-1];
        if (image != request_.download) {
            request_.key.clear();
            request_.name = suggestedName(*image);
        }
        request_.download = image;
        go(Page::Review);
    },Style::Primary,Symbol::Next);
    populate(*list);
    query->take_focus();
}

void Wizard::review() {
    const bool download = request_.source == Source::Download;
    const bool secure = card::hasReader && download && request_.download->secure;
    const bool vpmu = !download && isVpmu(request_.file);
    title(strings::reviewTitle,vpmu ? strings::vpmuReview : strings::reviewIntro);
    panel(left,body,content,72);
    std::string source, detail;
    if (download) {
        const auto &image = *request_.download;
        source = utf8(game_download::folderDisplayName(image) + strings::editionSeparator + image.version);
        detail = utf8(game_download::gigabytesText(image.bytes) + strings::downloadSize +
                      image.sizeLabel + strings::cardSize);
        if (image.profileId.empty()) detail += strings::unconfirmed;
    } else {
        source = showPath(request_.file.filename());
        detail = showPath(request_.file.parent_path());
    }
    item(left,body+1,content,download ? Symbol::Download : Symbol::Card,
         source,detail);
    text(left,237,content,21,strings::tableName,14,ink,true);
    auto *name = input(left,263,content,utf8(request_.name));
    name->maximum_size(140);
    name->when(FL_WHEN_CHANGED);
    name->callback([](Fl_Widget *w, void *data) {
        static_cast<Wizard *>(data)->request_.name = wide(static_cast<Fl_Input *>(w)->value());
    },this);
    text(left,304,content,21,strings::tableNameHint,13,muted);
    if (vpmu) {
        request_.libraryCandidates.clear();
        for (const auto &game : games_) request_.libraryCandidates.push_back(io::name(game.rom));
        const auto &libraries = request_.librarySource;
        const auto label = libraries.empty() ? strings::vpmuNeedFiles : showPath(libraries.filename());
        text(left,339,content-170,23,strings::vpmuLibraries,14,ink,true);
        text(left,364,content-170,21,label,13,muted)->copy_tooltip(showPath(libraries).c_str());
        button(right-145,343,145,strings::vpmuChoose,[this] {
            const auto file = choose(strings::vpmuLibraries,false,"Kiki ROM ZIP\t*.{zip,ZIP}");
            if (file.empty()) return;
            const auto path = rom_set_install::vpmuLibrarySource(io::name(file));
            if (path.empty()) { fail(strings::noVpmuLibraries); return; }
            request_.librarySource = io::path(path);
            go(Page::Review);
        },Style::Plain,Symbol::Folder);
    } else if constexpr (card::hasReader) {
        const auto label = secure ? strings::keyRequired : strings::keyOptional;
        text(left,339,content-170,23,label,14,ink,true);
        const auto key = request_.key.empty() ? strings::noFile : showPath(request_.key.filename());
        text(left,364,content-170,21,key,13,muted)->copy_tooltip(key.c_str());
        button(right-145,343,145,request_.key.empty() ? strings::chooseKey : strings::changeKey,[this] {
            const auto key = choose(strings::chooseKeyTitle);
            if (key.empty()) return;
            request_.key = key;
            go(Page::Review);
        },Style::Plain,Symbol::Key);
    }
    const auto path = showPath(host_.tables);
    text(left,402,103,25,strings::tablesFolder,13,muted,true);
    text(left+108,402,content-108,25,path,13,muted)->copy_tooltip(path.c_str());
    back(download ? Page::Catalog : Page::Sources);
    button(right-207,footer,207,download ? strings::downloadCreate : strings::createTable,[this,secure] {
        if (secure && request_.key.empty()) { fail(strings::missingKey); return; }
        start(strings::preparingGame,Page::Success,[this](Task &task, std::wstring &why) {
            return addGame(host_,request_,table_,task,why);
        });
    },Style::Primary,download ? Symbol::Download : Symbol::Plus);
}

void Wizard::success() {
    title(strings::tableCreated,strings::successIntro);
    panel(left,body,content,143);
    item(left,body+1,content,Symbol::Check,showPath(table_.vpx.filename()),showPath(table_.rom.filename()),lime);
    rule(left+1,body+71,content-2);
    item(left,body+72,content,Symbol::Folder,strings::tableFolder,showPath(table_.folder));
    std::string message;
    if (!gameSaved_) message = strings::gameSaveWarning;
    else if (romPlugins(host_).empty()) message = strings::supportMissing;
    if (gameSaved_ && !table_.catalogProfile) message += strings::unknownProfile;
    if (message.empty())
        notice(316,strings::exampleHint);
    else
        notice(316,message,Symbol::Error,amber);
    button(left,footer,97,strings::setup,[this] { go(Page::Home); },Style::Plain,Symbol::Back);
    button(right-357,footer,146,strings::addAnother,[this] { go(Page::Sources); },Style::Plain,Symbol::Plus);
    button(right-199,footer,199,strings::openTableFolder,[this] {
        if (!openFolder(table_.folder)) fail(strings::openManually + io::name(table_.folder));
    },Style::Primary,Symbol::Folder);
}
} // namespace kiki::lite::ui
