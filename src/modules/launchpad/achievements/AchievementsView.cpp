#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "platform/windows/style/ControlSurface.h"
#include "AchievementsView.h"
#include "PairedPlayerLogin.h"
#include "../artwork/InsiderArtworkButton.h"
#include "../artwork/InsiderArtworkDownload.h"
#include "../notes/InsiderNotice.h"
#include "../notes/NotificationPolicy.h"
#include "modules/workspace/shell/ThemedListBox.h"
#include "platform/windows/dialogs/OptionalNotice.h"
#include "platform/windows/style/Style.h"
#include "platform/windows/WindowRedrawBatch.h"
#include "../../../core/AsyncSnapshot.h"
#include "modules/runtime/engine/Engine.h"
#include "modules/runtime/host/RuntimeHostDetail.h"
#include "AchievementProgress.h"
#include "GameReports.h"
#include <commctrl.h>
#include "../../../platform/windows/RecordedTime.h"
#include "../../workspace/shell/ToolWindowChrome.h"
#include <uxtheme.h>
#include "../../../platform/windows/PortableEnvironment.h"

#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <gdiplus.h>
#include <wincrypt.h>
#include <algorithm>
#include <array>
#include <cmath>
#include "dashboard/DashboardHost.h"
#include "platform/windows/CentralDataRoot.h"

namespace ui_style = kiki::native::ui_style;

namespace kiki::native::achievements {
namespace {
constexpr wchar_t kWindowClass[] = L"KikiGadgetAchievements";
enum { IdProfile=100, IdList, IdSave, IdReload, IdImage, IdNoImage, IdOpen, IdUse, IdStatus, IdImport, IdEnabled, IdPlayer, IdFilter, IdMessageTitle, IdBadges, IdBadgeStatus, IdEditPlayer, IdAddPlayer, IdActivate, IdLogin, IdPlayerStatus, IdPair, IdPaired, IdCabinetStatus, IdLocal, IdOnline, IdHelp, IdRecent, IdWeb, IdLocalScan, IdGuests, IdHistory, IdFields=200 };
int scaled(HWND w,int v) { return kiki::native::dpi_scaling::scaled(w, v); }

}

struct View::Impl {
    HWND window=nullptr;
    HFONT font=nullptr,headingFont=nullptr;
    HBRUSH background=nullptr,panel=nullptr;
    RECT preview{}, badgeArea{}, achievementTitle{};
    RECT spinnerBounds{}, detailArea{};
    tool_theme::Theme theme() const {
        return {palette.background,palette.panel,palette.panel,palette.edge,
                palette.accent,palette.edge,palette.panel,palette.text,palette.muted};
    }
    void refreshTheme() {
        if(background)DeleteObject(background);
        if(panel)DeleteObject(panel);
        background=CreateSolidBrush(palette.background);
        panel=CreateSolidBrush(palette.panel);
        if(window) {
            for(int id:{IdProfile,IdPlayer,IdFilter})tool_chrome::applyComboTheme(control(id),theme());
            themed_list_box::apply(control(IdList),theme());
            themed_list_box::apply(control(IdHistory),theme());
            RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
        }
    }
    Palette palette;
    Library library;
    Catalogue catalogue;
    std::function<ViewerContext()> provider;
    ViewerContext context;
    ContextRequest contextRequest;
    ArtworkAction artworkAction;
    PlayerAction playerAction;
    bool downloading = false;
    std::wstring artworkRoot;
    insider_artwork::Inventory badges;
    std::map<std::string, std::wstring> badgeResults;
    std::wstring playerResult, cabinetResult;
    bool previewProfile = false;
    using Catalogues = std::vector<Catalogue>;
    std::shared_ptr<const Catalogues> cachedCatalogues;
    struct Snapshot {
        ViewerContext context;
        dashboard::Snapshot dashboardData;
        std::shared_ptr<const Catalogues> catalogues;
        int selected = -1;
        ProgressSnapshot progress;
        insider_artwork::Inventory badges;
        std::wstring error;
    };
    kiki::AsyncSnapshot<Snapshot> refreshWork;
    kiki::AsyncSnapshot<kiki_host_ic_pair_state> pairing;
    CabinetPath cabinetPath;
    CabinetLogin cabinetLogin;
    CabinetPath vpxSettings;
    std::wstring pairingIni;
    std::string ticket, connectedId, connectedName;
    uint32_t pairState = 0, pairAction = 0, failedChecks = 0;

    std::string playerUuid;
    std::map<std::string, AwardProgress> awards;
    bool progressLoaded=false;
    int filter=0;
    enum class Marker { Earned, Available, Pending };
    struct AchievementRow {
        size_t entry;
        Marker marker;
        std::wstring title;
    };
    std::vector<AchievementRow> visibleEntries;
    int earnedCount=0, availableCount=0;
    static constexpr wchar_t pendingText[]=L"Not supported yet";
    HWND markerTip=nullptr;
    int tipRow=-1;
    std::wstring progressMessage;
    std::wstring refreshError;
    bool messageVisible=false;
    int spinnerFrame=0;
    Marker markerFor(const json::Value &entry) const {
        const auto found=awards.find(text(entry,"key"));
        if(found!=awards.end() && found->second.earned)return Marker::Earned;
        // An objective or a counter is required. Points and progress_max alone
        // are present even on goals without an unlock rule.
        if(dashboard::hasTrigger(entry)) return Marker::Available;
        return Marker::Pending;
    }
    void refreshPlayers() {

        playerUuid=context.selectedPlayer.empty()?context.activePlayer:context.selectedPlayer;
        SendMessageW(control(IdPlayer),CB_RESETCONTENT,0,0);
        int selected=-1;
        for(size_t i=0;i<context.players.size();++i){
            const auto &player=context.players[i];
            auto label = player.name;
            if (!player.uuid.empty() && player.uuid == context.activePlayer) label += L" (active)";
            SendMessageW(control(IdPlayer),CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
            if(player.uuid==playerUuid)selected=static_cast<int>(i);
        }
        if(selected<0 && !context.players.empty()){selected=0;playerUuid=context.players[0].uuid;}
        if(context.players.empty()){playerUuid.clear();SendMessageW(control(IdPlayer),CB_ADDSTRING,0,reinterpret_cast<LPARAM>(L"No players yet"));selected=0;}
        SendMessageW(control(IdPlayer),CB_SETCURSEL,selected,0);
        EnableWindow(control(IdPlayer),!context.players.empty());
        if (!online && history && reportOwner!=playerUuid) {
            resetReports();
            refreshReports();
        }
    }
    std::vector<std::string> profiles;
    const std::wstring *selectedState=nullptr,*selectedProfile=nullptr;
    int profileIndex=-1,index=-1;
    bool loading=false;
    ULONG_PTR gdiplusToken=0;
    std::unique_ptr<Gdiplus::Image> badge;
    IStream *badgeStream=nullptr;
    std::wstring initialError;
    HWND control(int id) const { return GetDlgItem(window,id); }
    void status(const std::wstring &s) { progressMessage=s; updatePresentation(); }
    const json::Value::Array &entries() const {
        static const json::Value::Array empty;
        const auto *v=catalogue.document.find("achievements"); return v?v->array():empty;
    }
    void loadFields() {
        loading=true; badge.reset();
        if(badgeStream){badgeStream->Release();badgeStream=nullptr;}
        const json::Value *entry=index>=0 && static_cast<size_t>(index)<entries().size()? &entries()[index]:nullptr;
        if(entry) {
            std::string bytes;
            if(library.imageBytes(catalogue,index,&bytes) && SUCCEEDED(CreateStreamOnHGlobal(nullptr,TRUE,&badgeStream))){
                ULONG written=0;
                if(SUCCEEDED(badgeStream->Write(bytes.data(),static_cast<ULONG>(bytes.size()),&written)) && written==bytes.size()){
                    LARGE_INTEGER start{};badgeStream->Seek(start,STREAM_SEEK_SET,nullptr);
                    auto image=std::make_unique<Gdiplus::Image>(badgeStream,FALSE);
                    if(image->GetLastStatus()==Gdiplus::Ok)badge=std::move(image);
                }
            }
            status(progressMessage);
        }
        loading=false; InvalidateRect(window,nullptr,FALSE);
    }
    void fillList(int selected=0, int top=-1) {
        const WindowRedrawBatch redraw(control(IdList));
        loading=true;visibleEntries.clear();SendMessageW(control(IdList),LB_RESETCONTENT,0,0);
        earnedCount=availableCount=0;
        int chosen=0;
        for(size_t i=0;i<entries().size();++i){
            const auto &entry=entries()[i];
            const auto marker=markerFor(entry);
            if(marker==Marker::Earned)++earnedCount;
            if(marker!=Marker::Pending)++availableCount;
            if((filter==1 && marker!=Marker::Earned) || (filter==2 && marker!=Marker::Available))continue;
            if(static_cast<int>(i)==selected)chosen=static_cast<int>(visibleEntries.size());
            auto title=wide(achievementDisplayText(text(entry,"title")));
            visibleEntries.push_back({i,marker,title});
            // The list box exposes its native strings to assistive technology.
            if(marker==Marker::Pending)title+=std::wstring(L" — ")+pendingText;
            SendMessageW(control(IdList),LB_ADDSTRING,0,reinterpret_cast<LPARAM>(title.c_str()));
        }
        index=visibleEntries.empty()?-1:static_cast<int>(visibleEntries[chosen].entry);
        SendMessageW(control(IdList),LB_SETCURSEL,index<0?-1:chosen,0);
        if(top>=0)SendMessageW(control(IdList),LB_SETTOPINDEX,top,0);
        loading=false;loadFields();status(progressMessage);
    }
    std::string selectedGameFamily() const {
        if(!selectedProfile || selectedProfile->empty())return {};
        const auto id=utf8(*selectedProfile);
        return achievementGameFamily(id.substr(0,id.find('/')));
    }
    int catalogueIndexFor(const std::string &family) const {
        if(family.empty())return -1;
        if(cachedCatalogues) for(size_t i=0;i<cachedCatalogues->size();++i)
            if((*cachedCatalogues)[i].gameId==family)return static_cast<int>(i);
        return -1;
    }
    void followSelectedGame() {
        const int wanted=catalogueIndexFor(selectedGameFamily());
        if(wanted<0 || wanted==profileIndex)return;
        SendMessageW(control(IdProfile),CB_SETCURSEL,wanted,0);
        selectProfile(wanted);
    }
    std::wstring badgeTitle() const {
        if (catalogue.gameId.empty()) return L"Offline badges";
        const auto name = text(catalogue.document, "game_name");
        return L"Badges for " + wide(name.empty() ? catalogue.gameId : name);
    }
    void selectProfile(int selection) {
        if(!cachedCatalogues || selection<0 || static_cast<size_t>(selection)>=cachedCatalogues->size())return;
        profileIndex=selection;
        catalogue=(*cachedCatalogues)[selection];
        badges = {};
        awards.clear();progressLoaded=false;progressMessage=L"Loading achievements...";
        fillList();
        reload(false, false);
    }
    void reload(bool rebuild = false, bool follow = true) {
        refreshError.clear();
        auto work = contextRequest ? contextRequest() : ContextWork([snapshot = provider ? provider() : context](const auto &) { return snapshot; });
        const auto family = follow ? selectedGameFamily() : std::string();
        const auto chosen = catalogue.gameId;
        const auto selectedPlayer = follow ? std::string() : playerUuid;
        auto cached = rebuild ? std::shared_ptr<const Catalogues>() : cachedCatalogues;
        refreshWork.request([work = std::move(work), cached, source = library, family, chosen, selectedPlayer, root = artworkRoot,
                             forPage=dashboardView.pane!=nullptr, needCatalog=!cached || dashboardView.snapshot.catalog.empty(),
                             runtime=cabinetPath ? cabinetPath() : std::wstring(),
                             state = selectedState ? *selectedState : std::wstring(),
                             profile = selectedProfile ? *selectedProfile : std::wstring()](const auto &cancel) {
            Snapshot result;
            result.context = work(cancel);
            if (!selectedPlayer.empty() && std::any_of(result.context.players.begin(), result.context.players.end(),
                    [&](const auto &p) { return p.uuid == selectedPlayer; }))
                result.context.selectedPlayer = selectedPlayer;
            result.catalogues = cached;
            if (!result.catalogues) {
                auto loaded = std::make_shared<Catalogues>();
                for (const auto &id : source.profiles(&result.error)) {
                    if (cancel.load()) return result;
                    Catalogue item;
                    if (source.load(id, &item, &result.error)) loaded->push_back(std::move(item));
                }
                result.catalogues = std::move(loaded);
            }
            const auto &items = *result.catalogues;
            if (forPage && !cancel.load())
                result.dashboardData=dashboard::readSnapshot(result.context,items,runtime,root,state,profile,needCatalog,cancel);
            if (!items.empty()) result.selected = 0;
            for (size_t i = 0; i < items.size(); ++i)
                if (items[i].gameId == chosen) result.selected = static_cast<int>(i);
            for (size_t i = 0; i < items.size(); ++i)
                if (!family.empty() && items[i].gameId == family) result.selected = static_cast<int>(i);
            if (result.selected >= 0 && !cancel.load()) {
                result.badges = insider_artwork::inspect(root,
                    {insider_artwork::Kind::Badges, items[result.selected].gameId});
                result.progress.read(result.context, items[result.selected], result.context.selectedPlayer.empty()
                    ? result.context.activePlayer : result.context.selectedPlayer, &state, &profile);
            }
            return result;
        });
        updatePresentation();
        SetTimer(window, 1, 20, nullptr);
        SetTimer(window, 2, 80, nullptr);
    }
    void finishReload() {
        try {
            if (auto result = refreshWork.take()) {
                const auto previousGame = catalogue.gameId;
                const int previousIndex = index;
                const auto top = SendMessageW(control(IdList), LB_GETTOPINDEX, 0, 0);
                const bool cataloguesChanged = cachedCatalogues != result->catalogues;
                const bool playerChanged = playerUuid != result->context.selectedPlayer ||
                    context.selectedPlayer != result->context.selectedPlayer;
                bool playersChanged = context.activePlayer != result->context.activePlayer || context.players.size() != result->context.players.size();
                for (size_t i=0; !playersChanged && i<context.players.size(); ++i)
                    playersChanged = context.players[i].uuid != result->context.players[i].uuid ||
                                     context.players[i].name != result->context.players[i].name ||
                                     context.players[i].id != result->context.players[i].id;
                if (dashboardView.pane) {
                    auto &page=dashboardView;
                    if (playersChanged) page.invalidatePlayers();
                    const bool changed=!result->dashboardData.catalog.empty();
                    if (!changed) result->dashboardData.catalog=std::move(page.snapshot.catalog);
                    page.snapshot=std::move(result->dashboardData);
                    page.initialized=true;
                    if (changed) page.post(page.snapshot.catalog);
                    if (context.artwork!=result->context.artwork || cataloguesChanged) page.resetImages();
                }
                context = std::move(result->context);
                if (playersChanged || playerChanged || !cachedCatalogues) refreshPlayers();
                cachedCatalogues = std::move(result->catalogues);
                if (cataloguesChanged) {
                    profiles.clear();
                    SendMessageW(control(IdProfile), WM_SETREDRAW, FALSE, 0);
                    SendMessageW(control(IdProfile), CB_RESETCONTENT, 0, 0);
                    for (const auto &item : *cachedCatalogues) {
                        profiles.push_back(item.gameId);
                        const auto name = text(item.document, "game_name");
                        const auto label = wide(name.empty() ? item.gameId : name);
                        SendMessageW(control(IdProfile), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(label.c_str()));
                    }
                    SendMessageW(control(IdProfile), WM_SETREDRAW, TRUE, 0);
                    InvalidateRect(control(IdProfile), nullptr, FALSE);
                }
                bool progressChanged = progressLoaded != result->progress.progressLoaded ||
                    progressMessage != result->progress.progressMessage || awards.size() != result->progress.awards.size();
                for (const auto &[key, value] : awards) {
                    const auto found=result->progress.awards.find(key);
                    if(found==result->progress.awards.end() || found->second.earned!=value.earned ||
                       found->second.progress!=value.progress || found->second.earnedUnix!=value.earnedUnix) progressChanged=true;
                }
                const bool gameChanged = profileIndex != result->selected;
                profileIndex = result->selected;
                SendMessageW(control(IdProfile), CB_SETCURSEL, profileIndex, 0);
                catalogue = profileIndex >= 0 ? (*cachedCatalogues)[profileIndex] : Catalogue{};
                badges = result->badges;
                awards = std::move(result->progress.awards);
                progressLoaded = result->progress.progressLoaded;
                progressMessage = result->error.empty() ? result->progress.progressMessage : result->error;
                refreshError = !result->error.empty() ? result->error :
                    result->progress.failed ? result->progress.progressMessage : std::wstring();
                if (cataloguesChanged || playerChanged || gameChanged || progressChanged) {
                    const bool sameGame = previousGame == catalogue.gameId;
                    fillList(sameGame ? previousIndex : 0, sameGame ? top : 0);
                }
            }
        } catch (const std::exception &) {
            refreshError=L"The catalogue or player progress could not be read.";
            dashboardView.initialized=true;
        }
        if (!refreshWork.busy()) {
            KillTimer(window, 1);KillTimer(window, 2);
            updatePresentation();
            auto &page=dashboardView;
            page.publishData();
            if (!page.createdUuid.empty()) {
                const auto token=dashboard::localToken(context,page.createdUuid);
                page.createdUuid.clear();
                if (token.empty()) page.error("Player saved. Refresh to read the updated player list.");
                else page.send({{"type",dashboard::str("saved")},{"text",dashboard::str("Player created.")},
                                {"id",dashboard::str(token)}});
            }
        }
    }
    bool online = false, history = false, hasPlayerTools = false;
    bool readingMode = false, guestMenuOpen = false;
    std::string reportOwner, reportData;
    std::wstring reportStatus, ownerLabel;
    std::unique_ptr<Gdiplus::Bitmap> ownerPortrait;
    void loadPortrait(const std::string &avatar) {
        ownerPortrait=gdiplusToken ? dashboard::portrait(avatar) : nullptr;
        dashboardView.ownerImage=ownerPortrait ? dashboard::thumbnail(*ownerPortrait,96) : std::string();
    }
    std::vector<GameReport> reports;
    bool showingReports() const { return online || history; }

    void explain(bool requested = false) {
        if (!IsWindowVisible(window)) return;
        const auto settings = (std::filesystem::path(artworkRoot) / L"config" / L"ic-help.ini").wstring();
        // About explains both ways to play, even when the cabinet is offline.
        const bool aboutService = online || requested;
        const auto key = aboutService ? L"KikiIC" : L"LocalPlayers";
        if (!requested && !artworkRoot.empty() && GetPrivateProfileIntW(L"Dismissed",key,0,settings.c_str())) return;
        const auto message = aboutService ? notifications::insiderMessage :
            L"Local scores and achievements stay on this computer. Local Players mode pauses Kiki IC communication, "
            L"even on a paired cabinet. You can play without logging in.\r\n\r\n"
            L"Connect a profile to track online results with Kiki IC. Local records always stay separate.";
        const auto choice = notice::showOptional(GetAncestor(window, GA_ROOT), message,
            aboutService ? notifications::insiderTitle : L"Local players", notifications::hideLabel, L"Got it");
        if (choice != notice::OptionalChoice::Cancelled && !artworkRoot.empty())
            WritePrivateProfileStringW(L"Dismissed", key, choice == notice::OptionalChoice::Checked ? L"1" : L"0",
                                       settings.c_str());
    }
    void resetReports() {
        reportOwner.clear();
        reportData.clear();
        reports.clear();
        reportStatus.clear();
        SendMessageW(control(IdHistory),LB_RESETCONTENT,0,0);
    }
    void refreshReports() {
#ifdef KIKI_IC_MODE
        if (!showingReports() || !hasPlayerTools || guestMenuOpen || pairing.busy() || !dashboardView.deferred.empty() || pairState==KIKI_IC_PENDING ||
            pairState==KIKI_IC_CODE || !IsWindowVisible(window)) return;
        const auto owner = online ? connectedId : playerUuid;
        if (reportOwner != owner) resetReports();
        if (owner.empty()) { updatePresentation(); return; }
        reportOwner = owner;
        if (reportStatus.empty()) reportStatus = L"Reading game reports...";
        requestPair(KIKI_IC_RESULTS,true,online ? "dashboard" : playerUuid);
#endif
    }
    void showReports(const kiki_host_ic_pair_state &data) {
        const auto expected = online ? connectedId : playerUuid;
        if (!showingReports() || expected != reportOwner) return;
        if (!data.state || data.uuid != reportOwner) {
            resetReports();
            reportStatus = L"Results unavailable. Refresh to try again.";
            return;
        }
        reportStatus = wide(data.message);
        if (reportData==data.avatar) return;
        reportData = data.avatar;
        reports = gameReports(reportData);
        HWND list = control(IdHistory);
        const auto top = SendMessageW(list,LB_GETTOPINDEX,0,0);
        SendMessageW(list,WM_SETREDRAW,FALSE,0);
        SendMessageW(list,LB_RESETCONTENT,0,0);
        for (const auto &report : reports) {
            const auto label = wide(report.game + " " + report.state + " " + report.value);
            SendMessageW(list,LB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
        }
        if (top>0 && static_cast<size_t>(top)<reports.size()) SendMessageW(list,LB_SETTOPINDEX,top,0);
        SendMessageW(list,WM_SETREDRAW,TRUE,0);
        InvalidateRect(list,nullptr,FALSE);
    }
    void drawReport(const DRAWITEMSTRUCT *item) {
        if (item->itemID >= reports.size()) return;
        const auto &record = reports[item->itemID];
        auto dc=item->hDC;
        const auto px=[&](int n){return scaled(window,n);};
        RECT bounds=item->rcItem;
        const bool selected=(item->itemState&ODS_SELECTED)!=0;
        const auto fill=CreateSolidBrush(selected ? tool_theme::blendColor(palette.panel,palette.accent,1,7) : palette.panel);
        FillRect(dc,&bounds,fill); DeleteObject(fill);
        const auto previous = SelectObject(dc,font);
        SetBkMode(dc,TRANSPARENT);
        const bool award = record.state=="award", best = record.state=="score";
        const int split = bounds.right - (award ? px(152) : px(225));
        RECT title{bounds.left+px(16),bounds.top+px(6),split,bounds.top+px(31)};
        RECT detail{title.left,title.bottom,split,bounds.bottom-px(5)};
        RECT value{split,bounds.top,bounds.right-px(16),bounds.bottom};
        const auto flags = DT_END_ELLIPSIS|DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX;
        SetTextColor(dc,palette.text);
        DrawTextW(dc,wide(record.game).c_str(),-1,&title,flags);
        std::wstring description;
        if (award) description=wide(record.value);
        else if (best) description=L"Personal best";
        else {
            description=L"Player "+std::to_wstring(record.slot)+L"   ·   ";
            if (record.state=="final") description+=L"Final score";
            else if (record.state=="aborted") description+=L"Aborted";
            else description+=L"Last report · Ball "+std::to_wstring(record.ball);
            const auto date=recordedTimeText(record.when);
            if (!date.empty()) description+=L"   ·   "+date;
        }
        SetTextColor(dc,palette.muted);
        DrawTextW(dc,description.c_str(),-1,&detail,flags);
        SetTextColor(dc,(award||best) ? palette.accent : palette.text);
        DrawTextW(dc,award ? L"Earned" : wide(record.score()).c_str(),-1,&value,flags|DT_RIGHT);
        SelectObject(dc,previous);
        if(item->itemState & ODS_FOCUS) DrawFocusRect(dc,&bounds);
    }
    void localScan() {
        if (!playerAction || context.players.empty()) return;
        HMENU menu = CreatePopupMenu();
        if (!menu) return;
        const auto players = context.players;
        for (size_t i=0;i<players.size();++i) AppendMenuW(menu,MF_STRING,i+1,players[i].name.c_str());
        RECT anchor{};
        GetWindowRect(control(IdLocalScan),&anchor);
        const auto choice = TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTALIGN,anchor.right,anchor.bottom,0,window,nullptr);
        DestroyMenu(menu);
        if (choice>0 && static_cast<size_t>(choice)<=players.size()) {
            cabinetResult = playerAction(ic_player_window::PlayerAction::Login,players[choice-1].uuid);
            updatePresentation();
        }
    }
#ifdef KIKI_IC_MODE
    void guestMenu(const kiki_host_ic_pair_state &data) {
        KillTimer(window,6);
        if (!data.state) { cabinetResult=L"Guest access unavailable. Try again."; dashboardView.error(utf8(cabinetResult)); return; }
        const auto opened=GetTickCount64();
        const auto code=wide(data.code);
        const bool inviting=!code.empty() && data.seconds;
        if (inviting) SetTimer(window,6,data.seconds*1000,nullptr);
        cabinetResult=inviting ? L"Join code  "+code+L"   ·   ic.kiki-pinball.com > Account > Join as a guest" : wide(data.message);
        updatePresentation();
        if (!IsWindowVisible(window)) return;
        HMENU menu=CreatePopupMenu();
        if (!menu) return;
        if (inviting) {
            AppendMenuW(menu,MF_DISABLED|MF_STRING,0,(L"Join code   "+code+L"   ·   "+std::to_wstring(data.seconds)+L"s").c_str());
            AppendMenuW(menu,MF_STRING,4,L"Show QR code in browser");
            AppendMenuW(menu,MF_STRING,2,L"Stop inviting");
        } else AppendMenuW(menu,MF_STRING,1,L"Start inviting");
        AppendMenuW(menu,MF_STRING,3,L"Refresh guests");
        struct Guest {std::string id, name;};
        std::vector<Guest> guests;
        std::istringstream rows(data.avatar);
        std::string line;
        while (std::getline(rows,line)) {
            std::istringstream fields(line);
            std::string id,name,saved;
            if (!std::getline(fields,id,'\t') || !std::getline(fields,name,'\t') || !std::getline(fields,saved)) continue;
            const auto index=guests.size();
            guests.push_back({id,name});
            if (!index) AppendMenuW(menu,MF_SEPARATOR,0,nullptr);
            auto sub=CreatePopupMenu();
            if (!sub) continue;
            if (saved!="1") AppendMenuW(sub,MF_STRING,10+2*index,L"Grant permanent access");
            AppendMenuW(sub,MF_STRING,11+2*index,L"Remove access...");
            AppendMenuW(menu,MF_POPUP,reinterpret_cast<UINT_PTR>(sub),
                (L"@"+wide(name)+(saved=="1"?L"  ·  Saved":L"  ·  This table session")).c_str());
        }
        RECT anchor{};
        GetWindowRect(control(IdGuests),&anchor);
        if (dashboardView.ready) {
            POINT at{};
            if (GetCursorPos(&at)) { anchor.right=at.x; anchor.bottom=at.y; }
            if (!inviting && *data.message) dashboardView.feedback(data.message);
        }
        guestMenuOpen=true;
        const auto choice=TrackPopupMenu(menu,TPM_RETURNCMD|TPM_RIGHTALIGN,anchor.right,anchor.bottom,0,window,nullptr);
        guestMenuOpen=false;
        DestroyMenu(menu);
        if (choice==1) requestPair(KIKI_IC_INVITE);
        if (choice==2) requestPair(KIKI_IC_CLOSE_INVITE);
        if (choice==3) requestPair(KIKI_IC_GUESTS);
        if (choice==4 && inviting) {
            const auto elapsed=(GetTickCount64()-opened+999)/1000;
            if (elapsed>=data.seconds) requestPair(KIKI_IC_GUESTS);
            else ShellExecuteW(window,L"open",(L"https://ic.kiki-pinball.com/#invite="+code+L","+std::to_wstring(data.seconds-elapsed)).c_str(),nullptr,nullptr,SW_SHOWNORMAL);
        }
        if (choice>=10 && static_cast<size_t>((choice-10)/2)<guests.size()) {
            const auto &guest=guests[(choice-10)/2];
            if (!(choice%2)) requestPair(KIKI_IC_SAVE_GUEST,false,guest.id);
            else {
                const auto prompt=L"Remove @"+wide(guest.name)+L"'s access?\n\nThis prevents future logins. Players already signed in keep playing until the game signs them out.";
                if (MessageBoxW(window,prompt.c_str(),L"Remove guest",MB_YESNO|MB_DEFBUTTON2|MB_ICONQUESTION)==IDYES)
                    requestPair(KIKI_IC_REMOVE_GUEST,false,guest.id);
            }
        }
    }
#endif
    void requestPair(uint32_t action, bool preview = false, std::string argument = {}) {
        if (pairing.busy() || !cabinetPath) return;
#ifdef KIKI_IC_MODE
        if (action>=KIKI_IC_MODE && (pairState==KIKI_IC_CODE || pairState==KIKI_IC_PENDING)) return;
#endif
        KillTimer(window, 4);
        pairAction = action;
        previewProfile = preview;
        try {
#ifdef KIKI_IC_MODE
            if (action < KIKI_IC_MODE) argument = ticket;
#else
            argument = ticket;
#endif
#ifdef KIKI_IC_DISCONNECT
            if (action == KIKI_IC_DISCONNECT) argument = connectedId;
#endif
            // Keep the same VPX installation through all polls and approval.
            if (action == KIKI_IC_BEGIN
#ifdef KIKI_IC_CONNECT
                || action == KIKI_IC_CONNECT
#endif
            ) pairingIni = vpxSettings();
            pairing.request([action, path=cabinetPath(), id=argument, ini=pairingIni](const std::atomic<bool>&) {
                auto result = engine::record<kiki_host_ic_pair_state>();
                engine::Engine host;
                std::string error;
                if (path.empty() || !host.load(path,error)) result.state = 0;
                else {
                    auto status=host.api().ic_pair(action,id.c_str(),&result);
#ifdef KIKI_IC_MODE
                    // A previous runtime only implements the website snapshot.
                    if (action==KIKI_IC_RESULTS && id=="dashboard" && status==KIKI_HOST_NOT_FOUND) {
                        result=engine::record<kiki_host_ic_pair_state>();
                        status=host.api().ic_pair(action,"synced",&result);
                    }
#endif
                    if (status) result.state=0;
                    else enableLoginAfterPairing(action, result, ini);
                }
                return result;
            });
#ifdef KIKI_IC_MODE
            if (action < KIKI_IC_MODE)
#endif
            if (action != KIKI_IC_CHECK) cabinetResult = action == KIKI_IC_PROFILE ?
                L"Loading paired player..." : L"Contacting Kiki IC...";
            SetTimer(window, 3, 100, nullptr);
        } catch (...) {
            cabinetResult = L"Pairing unavailable. Try again.";
            dashboardView.afterMode=0;
            readingMode=false;
            dashboardView.error(utf8(cabinetResult));
        }
        updatePresentation();
    }
    void finishPair() {
        try {
            auto result = pairing.take();
            if (!result) return;
#ifdef KIKI_IC_MODE
            if (pairAction >= KIKI_IC_MODE) {
                KillTimer(window,3);
                if (pairAction == KIKI_IC_MODE || pairAction == KIKI_IC_USE_LOCAL || pairAction == KIKI_IC_USE_ONLINE) {
                    const bool introducing=readingMode;
                    const auto afterMode=std::exchange(dashboardView.afterMode,0u);
                    readingMode = false;
                    if (!result->state) {
                        playerResult = cabinetResult = L"Player settings unavailable. Check the runtime.";
                        hasPlayerTools=false;
                        dashboardView.error(utf8(cabinetResult));
                        updatePresentation();
                        return;
                    }
                    hasPlayerTools = true;
                    const bool changed = online != (result->seconds != 0);
                    online = result->seconds != 0;
                    if (changed) {
                        dashboardView.invalidatePlayers();
                        history = false;
                        resetReports();
                        playerResult.clear();
                        cabinetResult.clear();
                    }
                    layout();
                    if (afterMode && online) requestPair(afterMode);
                    else if (afterMode) dashboardView.error("Kiki IC is paused. Resume to get a code.");
                    // PROFILE is a local cached read. A paused cabinet never requests synced records.
                    else if (online || dashboardView.pane) requestPair(KIKI_IC_PROFILE,true);
                    else if (history) refreshReports();
                    // The tab already handles its introduction and the saved dismissal.
                    if (changed && !introducing) explain();
                } else if (pairAction == KIKI_IC_RESULTS) {
                    showReports(*result);
#ifdef KIKI_IC_ADD_PLAYER
                } else if (pairAction == KIKI_IC_ADD_PLAYER) {
                    const std::string rows=result->avatar;
                    const auto end=rows.find_last_not_of("\r\n");
                    const auto start=end==rows.npos ? 0 : rows.rfind('\n',end)+1;
                    const auto uuid=rows.substr(start,rows.find('\t',start)-start);
                    if (!result->state || uuid.size()!=36 ||
                        uuid.find_first_not_of("0123456789abcdefABCDEF-")!=uuid.npos) {
                        dashboardView.error("Player could not be saved. Check the roster and try again.");
                    } else {
                        dashboardView.createdUuid=playerUuid=uuid;
                        if (context.selectPlayer) context.selectPlayer(uuid);
                        reload(false,false);
                    }
#endif
                } else guestMenu(*result);
                updatePresentation();
                dashboardView.publishData();
                return;
            }
#endif
            if (pairAction == KIKI_IC_CHECK && !result->state && ++failedChecks <= 2) {
                KillTimer(window, 3);
                if (const auto queued=std::exchange(dashboardView.queuedPair,0u)) {
                    requestPair(queued);
                    return;
                }
                cabinetResult = L"Cannot check pairing. Retrying...";
                dashboardView.feedback(utf8(cabinetResult));
                SetTimer(window, 4, 2000, nullptr);
                updatePresentation();
                return;
            }
            failedChecks = 0;
            const auto previousOwner=connectedId;
            const bool changed=pairState!=result->state || ticket!=result->ticket;
            pairState = result->state;
            ticket = result->ticket;
            if (pairState == KIKI_IC_LINKED) {
                if (connectedId != result->uuid) resetReports();
                connectedId = result->uuid;
                connectedName = result->username;
                dashboardView.ownerName=result->name;
                dashboardView.ownerInitials=result->initials;
                ownerLabel = wide(result->name);
                loadPortrait(result->avatar);
                if (*result->initials) ownerLabel += L" (" + wide(result->initials) + L")";
            } else if (pairAction == KIKI_IC_PROFILE
#ifdef KIKI_IC_DISCONNECT
                       || (pairAction == KIKI_IC_DISCONNECT && pairState == KIKI_IC_CLOSED)
#endif
            ) {
                connectedId.clear();
                connectedName.clear();
                ownerLabel.clear();
                ownerPortrait.reset();
                dashboardView.ownerName.clear();
                dashboardView.ownerInitials.clear();
                dashboardView.ownerImage.clear();
                resetReports();
            }
            if (previousOwner!=connectedId) dashboardView.invalidatePlayers();
            if (pairAction == KIKI_IC_PROFILE) {
                if (previewProfile)
                    cabinetResult = pairState == KIKI_IC_LINKED ? wide(result->message) :
                        L"Connect this cabinet to use your Kiki IC profile.";
                else cabinetResult = pairState == KIKI_IC_LINKED && cabinetLogin ?
                    cabinetLogin(result->uuid) : L"Connect this cabinet first.";
            }
            else cabinetResult = pairState ? wide(result->message) : L"Pairing unavailable. Try again.";
            const auto queued=std::exchange(dashboardView.queuedPair,0u);
            // A pending poll may complete between a click and the next timer.
            // Replay only on the very same stage and ticket the user saw.
            if (queued && !changed && (pairState==KIKI_IC_CODE || pairState==KIKI_IC_PENDING)) {
                KillTimer(window,3);
                requestPair(queued);
                return;
            }
            if (pairState == KIKI_IC_CODE || pairState == KIKI_IC_PENDING)
                SetTimer(window, 4, 2000, nullptr);
            publishDashboard();
            dashboardView.publishData();
            publishPair(*result,changed);
        } catch (...) {
            pairState = 0;
            readingMode=false;
            dashboardView.afterMode=dashboardView.queuedPair=0;
            dashboardView.pairMessage.clear();
            cabinetResult = L"Pairing unavailable. Try again.";
            dashboardView.error(utf8(cabinetResult));
        }
        KillTimer(window, 3);
        updatePresentation();
        if (online && pairState==KIKI_IC_LINKED && (previewProfile || pairAction!=KIKI_IC_PROFILE)) refreshReports();
    }
#ifdef KIKI_IC_CONNECT
    void manageConnection() {
        const auto account = wide(connectedName);
        const auto player = connectedId;
        HMENU menu = CreatePopupMenu();
        if (!menu) return;
        AppendMenuW(menu,MF_STRING,1,L"Re-pair cabinet");
        AppendMenuW(menu,MF_STRING,2,L"Re-pair with approval");
        AppendMenuW(menu,MF_STRING,3,L"Remove connection...");
        RECT bounds{};
        GetWindowRect(control(IdPair),&bounds);
        const auto choice = TrackPopupMenu(menu,TPM_RETURNCMD | TPM_RIGHTALIGN,
            bounds.right,bounds.bottom,0,window,nullptr);
        DestroyMenu(menu);
        if (player != connectedId) return;
        if (choice == 1) requestPair(KIKI_IC_CONNECT);
        if (choice == 2) requestPair(KIKI_IC_BEGIN);
        if (choice == 3) {
            const auto prompt = L"Disconnect @" + account +
                L" from this cabinet? Their profile, scores, achievements and local saves will stay.";
            if (MessageBoxW(window,prompt.c_str(),L"Remove connection",MB_YESNO | MB_DEFBUTTON2 |
                            MB_ICONQUESTION) == IDYES && connectedId == player)
                requestPair(KIKI_IC_DISCONNECT);
        }
    }
#endif
    void command(int id,int notification) {
        if(loading)return;
        if (notification==BN_CLICKED) {
            if (id==IdLocal || id==IdOnline) {
                if (pairing.busy() || pairState==KIKI_IC_PENDING || pairState==KIKI_IC_CODE) return;
#ifdef KIKI_IC_MODE
                requestPair(id==IdOnline ? KIKI_IC_USE_ONLINE : KIKI_IC_USE_LOCAL);
#else
                online=id==IdOnline;
                layout();
                if (online) requestPair(KIKI_IC_PROFILE,true);
#endif
                return;
            }
            if (id==IdHelp) { explain(true); return; }
            if (id==IdWeb) {
                ShellExecuteW(window,L"open",L"https://ic.kiki-pinball.com/#profile",nullptr,nullptr,SW_SHOWNORMAL);
                return;
            }
            if (id==IdLocalScan) { localScan(); return; }
#ifdef KIKI_IC_MODE
            if (id==IdGuests) { requestPair(KIKI_IC_GUESTS); return; }
#endif
            if (id==IdRecent) {
                history=!history;
                resetReports();
                layout();
                if (history) refreshReports();
                return;
            }
        }
        if ((id == IdPair || id == IdPaired) && notification == BN_CLICKED && !pairing.busy()) {
            if (pairState == KIKI_IC_PENDING) requestPair(id == IdPair ? KIKI_IC_ACCEPT : KIKI_IC_CANCEL);
            else if (pairState == KIKI_IC_CODE) requestPair(KIKI_IC_CANCEL);
#ifdef KIKI_IC_CONNECT
            else if (connectedId.empty()) requestPair(id == IdPair ? KIKI_IC_CONNECT : KIKI_IC_BEGIN);
            else if (id == IdPair) manageConnection();
#else
            else if (id == IdPair) requestPair(KIKI_IC_BEGIN);
#endif
            else requestPair(KIKI_IC_PROFILE);
            return;
        }
        if(id==IdReload) {
            playerResult.clear();
            if (online) requestPair(KIKI_IC_PROFILE,true);
            else if (history) refreshReports();
            else reload(true);
            return;
        }
        if (id >= IdEditPlayer && id <= IdLogin && notification == BN_CLICKED) {
            if (!playerAction || !IsWindowEnabled(control(id))) return;
            using Action = ic_player_window::PlayerAction;
            const auto action = id == IdEditPlayer ? Action::Edit : id == IdAddPlayer ? Action::Add :
                                id == IdActivate ? Action::Activate : Action::Login;
            playerResult = playerAction(action, playerUuid);
            if (action == Action::Activate || action == Action::Login) reload(false, false);
            else updatePresentation();
            return;
        }
        if (id == IdBadges && notification == BN_CLICKED) {
            if (canDownloadBadges()) {
                const auto family = catalogue.gameId;
                const auto name = text(catalogue.document, "game_name");
                artworkAction(family, wide(name.empty() ? family : name));
            }
            return;
        }
        if(id==IdPlayer && notification==CBN_SELCHANGE){const auto selected=SendMessageW(control(IdPlayer),CB_GETCURSEL,0,0);if(selected>=0 && static_cast<size_t>(selected)<context.players.size()){playerResult.clear();playerUuid=context.players[selected].uuid;if(history){resetReports();refreshReports();}awards.clear();progressLoaded=false;progressMessage=L"Loading achievements...";fillList(index);if(context.selectPlayer)context.selectPlayer(playerUuid);reload(false, false);}return;}
        if(id==IdFilter && notification==CBN_SELCHANGE){filter=static_cast<int>(SendMessageW(control(IdFilter),CB_GETCURSEL,0,0));fillList();return;}
        if(id==IdProfile && notification==CBN_SELCHANGE){selectProfile(static_cast<int>(SendMessageW(control(IdProfile),CB_GETCURSEL,0,0)));return;}
        if(id==IdList && notification==LBN_SELCHANGE){const auto selected=SendMessageW(control(IdList),LB_GETCURSEL,0,0);index=selected>=0 && static_cast<size_t>(selected)<visibleEntries.size()?static_cast<int>(visibleEntries[selected].entry):-1;loadFields();}
    }
    HWND make(const wchar_t *kind,const wchar_t *caption,int id,DWORD style) {
        HWND c=tool_chrome::addChild(window,GetModuleHandleW(nullptr),kind,caption,style,id);
        SendMessageW(c,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);return c;
    }
    void showMarkerTip(HWND list,int row,POINT anchor={}) {
        if(!markerTip || tipRow==row)return;
        tipRow=row;
        TOOLINFOW tool{};
        tool.cbSize=sizeof(tool);
        tool.hwnd=list;
        tool.uId=IdList;
        if(row>=0) {
            TRACKMOUSEEVENT leave{sizeof(leave),TME_LEAVE,list,0};
            TrackMouseEvent(&leave);
            ClientToScreen(list,&anchor);
            SendMessageW(markerTip,TTM_TRACKPOSITION,0,MAKELPARAM(anchor.x,anchor.y));
        }
        SendMessageW(markerTip,TTM_TRACKACTIVATE,row>=0,reinterpret_cast<LPARAM>(&tool));
    }
    static LRESULT CALLBACK markerHover(HWND list,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR id,DWORD_PTR data) {
        auto &view=*reinterpret_cast<Impl*>(data);
        switch(msg) {
        case WM_MOUSEMOVE: {
            const POINT point{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            const auto hit=SendMessageW(list,LB_ITEMFROMPOINT,0,lp);
            const size_t row=LOWORD(hit);
            RECT bounds{};
            if(!HIWORD(hit) && row<view.visibleEntries.size() && view.visibleEntries[row].marker==Marker::Pending &&
               SendMessageW(list,LB_GETITEMRECT,row,reinterpret_cast<LPARAM>(&bounds))!=LB_ERR) {
                bounds.right=bounds.left+scaled(list,38);
                bounds.left+=scaled(list,6);
                if(PtInRect(&bounds,point)) {
                    view.showMarkerTip(list,static_cast<int>(row),{bounds.right,bounds.top});
                    break;
                }
            }
            view.showMarkerTip(list,-1);
            break;
        }
        case WM_MOUSELEAVE: case WM_MOUSEWHEEL: case WM_VSCROLL: case WM_KEYDOWN: case WM_CHAR:
        case WM_LBUTTONDOWN: case WM_SHOWWINDOW: case WM_SIZE: case LB_SETTOPINDEX: case LB_RESETCONTENT:
            view.showMarkerTip(list,-1);
            break;
        case WM_NCDESTROY:
            RemoveWindowSubclass(list,markerHover,id);
            break;
        }
        return DefSubclassProc(list,msg,wp,lp);
    }
    void createMarkerTip() {
        const auto list=control(IdList);
        markerTip=CreateWindowExW(WS_EX_TOPMOST|WS_EX_NOACTIVATE,TOOLTIPS_CLASSW,nullptr,
            WS_POPUP|TTS_ALWAYSTIP|TTS_NOPREFIX,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,CW_USEDEFAULT,
            window,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!markerTip)return;
        TOOLINFOW tool{};
        tool.cbSize=sizeof(tool);
        tool.hwnd=list;
        tool.uId=IdList;
        tool.uFlags=TTF_TRACK|TTF_ABSOLUTE;
        tool.lpszText=const_cast<wchar_t*>(pendingText);
        if(SendMessageW(markerTip,TTM_ADDTOOLW,0,reinterpret_cast<LPARAM>(&tool)))
            SetWindowSubclass(list,markerHover,IdList,reinterpret_cast<DWORD_PTR>(this));
    }
    dashboard::Panel dashboardView;

    void publishDashboard() {
        namespace ui=dashboard;
        auto &page=dashboardView;
        if (!page.ready) return;
        ui::Value owner;
        if (!connectedId.empty()) {
            owner=ui::Value(ui::Object{{"id",ui::str("online")},{"name",ui::str(page.ownerName)},
                {"handle",ui::str(connectedName)},{"initials",ui::str(page.ownerInitials)},
                {"web",ui::Value(true)},{"image",ui::str(page.ownerImage)}});
        }
        const auto ownerId=online ? connectedId : std::string();
        const auto selected=ui::localToken(context,playerUuid);
        const auto issue=refreshError.empty() ? page.snapshot.warning : refreshError;
        const auto keys=page.keys.read ? page.keys.read() : PlayerKeys{};
        const auto state=ui::encode({
            {"type",ui::str("state")},{"version",ui::number(page.version)},
            {"ready",ui::Value(page.initialized && !readingMode)},{"available",ui::Value(hasPlayerTools)},
            {"online",ui::Value(online)},{"owner",std::move(owner)},{"selected",ui::str(selected)},
            {"defaultId",ui::str(ui::localToken(context,context.activePlayer))},
            {"players",ui::Value(page.snapshot.players)},{"keys",ui::keyMessage(keys,context,ownerId)},
            {"records",!ownerId.empty() && reportOwner==ownerId ? ui::records(reports) : ui::Value(ui::Array{})},
            {"reportStatus",ui::str(reportStatus)},{"issue",ui::str(issue)},{"downloading",ui::Value(downloading)}});
        if (state!=page.lastState) {
            page.post(state);
            page.lastState=state;
        }
    }

    void publishPair(const kiki_host_ic_pair_state &reply, bool changed) {
        namespace ui=dashboard;
        auto &page=dashboardView;
        if (pairAction==KIKI_IC_PROFILE) return;
        if (changed) ++page.sequence;
        const bool pending=pairState==KIKI_IC_PENDING || pairState==KIKI_IC_CODE;
        ui::Object status{{"type",ui::str("pair")},{"sequence",ui::number(page.sequence)}};
        if (pending) {
            status["stage"]=ui::str(pairState==KIKI_IC_CODE ? "code" : "approval");
            status["seconds"]=ui::number(reply.seconds);
            if (pairState==KIKI_IC_CODE) status["code"]=ui::str(reply.code);
            else status["requester"]=ui::Value(ui::Object{{"name",ui::str(reply.name)},
                {"handle",ui::str(reply.username)},{"initials",ui::str(reply.initials)},
                {"image",ui::str(ui::avatarImage(reply.avatar,artworkRoot))}});
        } else {
            status["stage"]=ui::str(pairState==KIKI_IC_LINKED ? "linked" : pairState ? "closed" : "error");
            status["text"]=ui::str(cabinetResult);
        }
        const auto encoded=ui::encode(std::move(status));
        page.pairMessage=pending ? encoded : std::string();
        page.post(encoded);
    }

    void openDashboard() {
        auto &page=dashboardView;
        page.activate();
        for (int id=IdProfile;id<=IdHistory;++id)
            if (auto item=control(id)) ShowWindow(item,SW_HIDE);
        publishDashboard();
        page.post(page.snapshot.catalog);
        page.publishData();
        page.post(page.pairMessage);
    }

    void nativeFallback() {
        if (!dashboardView.pane) return;
        dashboardView.shutdown();
        for (int id:{IdLocal,IdOnline,IdHelp,IdReload}) ShowWindow(control(id),SW_SHOWNA);
        layout();
        updatePresentation();
        InvalidateRect(window,nullptr,TRUE);
    }

    void handleDashboardMessage() {
        namespace ui=dashboard;
        auto &page=dashboardView;
        if (page.inbox.empty() || !page.pane) return;
        auto message=std::move(page.inbox.front());
        page.inbox.pop_front();
        ui::Value event;
        if (!json::parse(message,&event,nullptr,2048) || !event.isObject()) return;
        const auto action=text(event,"action"), id=text(event,"id"), game=text(event,"game");
        const auto flag=[&](const char *field) {
            const auto *value=event.find(field);
            return value && value->boolean();
        };
        if (action=="ready") { openDashboard(); return; }
        if (!page.ready) return;
        if (action=="stopCapture") { page.keys.stop(); return; }
        if (action=="editing") { page.editing=flag("active"); return; }
        if (action=="image" || action=="stock") {
            if (action=="stock" && cachedCatalogues && ui::lookup(*cachedCatalogues,game))
                page.queue("stock:"+game);
            if (action=="image" && (!id.compare(0,4,"art:") || !id.compare(0,6,"badge:"))) page.queue(id);
            return;
        }
        if (!IsWindowVisible(window)) return;
        if (ui::count(event,"version")!=page.version) {
            page.error("Players changed. Please choose again.");
            return;
        }
        if (action=="about" || action=="web") {
            command(action=="about" ? IdHelp : IdWeb,BN_CLICKED);
            return;
        }
        if (action=="accept" || action=="cancel") {
            if (ui::count(event,"sequence")!=page.sequence ||
                (pairState!=KIKI_IC_PENDING && (action=="accept" || pairState!=KIKI_IC_CODE))) {
                page.error("The pairing request changed. Check the current code.");
                return;
            }
            const uint32_t operation=action=="accept" ? KIKI_IC_ACCEPT : KIKI_IC_CANCEL;
            if (pairing.busy()) {
                if (pairAction==KIKI_IC_CHECK) page.queuedPair=operation;
                else page.error("A pairing request is already in progress.");
            } else requestPair(operation);
            return;
        }
        if (pairState==KIKI_IC_CODE || pairState==KIKI_IC_PENDING) return;
        const auto slot=ui::count(event,"slot",ui::keyCount);
        if (action=="capture") { page.keys.start(window,slot); return; }
        if (action=="saveKey" || action=="clear") {
            const auto owner=online ? connectedId : std::string();
            const auto player=ui::playerId(context,owner,id);
            const auto active=owner.empty() ? ui::localToken(context,context.activePlayer) : "online";
            const auto failure=page.keys.assign(slot,player,action=="clear",id==active);
            if (!failure.empty()) page.error(utf8(failure));
            else {
                publishDashboard();
                page.feedback(action=="clear" ? "Player key cleared." : "Player key saved.","saved");
            }
            return;
        }
        if (action=="select" || action=="edit" || action=="default") {
            const auto *player=ui::local(context,id);
            if (!player || player->uuid.empty()) { page.error("Select a saved player."); return; }
            const auto uuid=player->uuid;
            if (action=="select") {
                playerUuid=uuid;
                if (context.selectPlayer) context.selectPlayer(uuid);
                reload(false,false);
            } else if (playerAction) {
                using Action=ic_player_window::PlayerAction;
                page.feedback(utf8(playerAction(action=="edit"?Action::Edit:Action::Activate,uuid)));
                if (action=="default") reload(false,false);
            }
            return;
        }
        if (action=="badges") {
            if (!cachedCatalogues || downloading || !artworkAction) return;
            if (const auto *item=ui::lookup(*cachedCatalogues,game))
                artworkAction(item->gameId,wide(text(item->document,"game_name")));
            return;
        }
        if (action=="copy") {
            if (online && !connectedId.empty() && ui::copyProfileLink(window,connectedName))
                page.feedback("Profile link copied.","saved");
            else page.error("Could not copy this profile link.");
            return;
        }
        if (action=="refresh") {
            page.resetImages();
            reload(true,false);
#ifdef KIKI_IC_MODE
            if (!pairing.busy()) requestPair(KIKI_IC_MODE,true);
#endif
            return;
        }
#ifdef KIKI_IC_MODE
        // An automatic read should not eat the user's first click. Queue one
        // explicit action and recheck the roster generation before using it.
        if (pairing.busy() && (pairAction==KIKI_IC_RESULTS || pairAction==KIKI_IC_PROFILE ||
                              pairAction==KIKI_IC_MODE) && page.deferred.empty()) {
            page.deferred=std::move(message);
            return;
        }
#endif
        if (pairing.busy() || !cabinetPath) {
            page.error(pairing.busy() ? "Finishing another request. Try again in a moment." :
                                        "A compatible Kiki runtime is required.");
            return;
        }
        if (action=="create") {
#ifdef KIKI_IC_ADD_PLAYER
            const auto name=text(event,"name"), initials=text(event,"initials");
            if (name.empty() || name.size()>64 || initials.size()>3 ||
                initials.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=initials.npos ||
                std::any_of(name.begin(),name.end(),[](unsigned char c){return c<32 || c==127;})) {
                page.error("Check the player name and initials.");
                return;
            }
            if (hasPlayerTools && isCentralDataReference(artworkRoot,{})) {
                requestPair(KIKI_IC_ADD_PLAYER,false,"\t\t"+name+"\t"+initials);
                return;
            }
#endif
            if (playerAction) {
                page.feedback("Use the local player editor to finish creating this player.","saved");
                page.feedback(utf8(playerAction(ic_player_window::PlayerAction::Add,{})));
            } else page.error("The local player editor is unavailable.");
            return;
        }
#ifdef KIKI_IC_MODE
        if (action=="pause" || action=="resume")
            requestPair(action=="pause" ? KIKI_IC_USE_LOCAL : KIKI_IC_USE_ONLINE);
        else if (action=="guests" && online && !connectedId.empty()) requestPair(KIKI_IC_GUESTS);
#ifdef KIKI_IC_DISCONNECT
        else if (action=="remove" && online && !connectedId.empty()) requestPair(KIKI_IC_DISCONNECT);
#endif
        else if (action=="begin") {
            uint32_t operation=KIKI_IC_BEGIN;
#ifdef KIKI_IC_CONNECT
            if (!flag("approval")) operation=KIKI_IC_CONNECT;
#endif
            if (online) requestPair(operation);
            else {
                page.afterMode=operation;
                requestPair(KIKI_IC_USE_ONLINE);
            }
        }
#endif
    }

    void create() {
        font=ui_style::createPixelFont(-scaled(window,ui_style::font::bodyPixels), FW_NORMAL, ui_style::font::bodyFace);
        headingFont=ui_style::createPixelFont(-scaled(window,ui_style::font::headingPixels), FW_SEMIBOLD, ui_style::font::bodyFace);
        Gdiplus::GdiplusStartupInput input;Gdiplus::GdiplusStartup(&gdiplusToken,&input,nullptr);
        make(L"COMBOBOX",L"",IdProfile,CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL|WS_TABSTOP);
        make(L"LISTBOX",L"",IdList,LBS_NOTIFY|LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|LBS_NOINTEGRALHEIGHT|WS_VSCROLL|WS_TABSTOP);
        SendMessageW(control(IdList),LB_SETITEMHEIGHT,0,scaled(window,38));
        make(L"BUTTON",L"Local players",IdLocal,WS_TABSTOP);
        make(L"BUTTON",L"Kiki IC",IdOnline,WS_TABSTOP);
        make(L"BUTTON",L"About",IdHelp,WS_TABSTOP);
        make(L"BUTTON",L"Recent games",IdRecent,WS_TABSTOP);
        make(L"BUTTON",L"View profile",IdWeb,WS_TABSTOP);
        make(L"BUTTON",L"Invite players",IdGuests,WS_TABSTOP);
        make(L"BUTTON",L"Log in local player",IdLocalScan,WS_TABSTOP);
        make(L"LISTBOX",L"",IdHistory,LBS_OWNERDRAWFIXED|LBS_HASSTRINGS|LBS_NOINTEGRALHEIGHT|WS_VSCROLL|WS_TABSTOP);
        SendMessageW(control(IdHistory),LB_SETITEMHEIGHT,0,scaled(window,62));
        make(L"BUTTON",L"Refresh",IdReload,WS_TABSTOP);
        make(L"BUTTON",L"Download Stern badges",IdBadges,WS_TABSTOP);
        make(L"STATIC",L"",IdBadgeStatus,SS_LEFT|SS_NOPREFIX);
        make(L"BUTTON",L"Edit",IdEditPlayer,WS_TABSTOP);
        make(L"BUTTON",L"Add player",IdAddPlayer,WS_TABSTOP);
        make(L"BUTTON",L"Set active",IdActivate,WS_TABSTOP);
        make(L"BUTTON",L"Log in",IdLogin,WS_TABSTOP);
        make(L"BUTTON",L"Connect cabinet",IdPair,WS_TABSTOP);
        make(L"BUTTON",L"Paired login",IdPaired,WS_TABSTOP);
        make(L"STATIC",L"",IdPlayerStatus,SS_LEFT|SS_NOPREFIX);
        make(L"STATIC",L"",IdCabinetStatus,SS_LEFT|SS_NOPREFIX);
        make(L"STATIC",L"",IdStatus,SS_CENTER|SS_NOPREFIX);
        make(L"STATIC",L"",IdMessageTitle,SS_CENTER|SS_NOPREFIX);
        SendMessageW(control(IdMessageTitle),WM_SETFONT,reinterpret_cast<WPARAM>(headingFont),FALSE);
        for(int id:{IdPlayer,IdFilter})make(L"COMBOBOX",L"",id,CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL|WS_TABSTOP);
        for(auto label:{L"All achievements",L"Earned",L"Not earned yet"})SendMessageW(control(IdFilter),CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label));
        SendMessageW(control(IdFilter),CB_SETCURSEL,0,0);
        dialog_chrome::watchButtons(window);
        refreshTheme();
        createMarkerTip();
        refreshError=initialError;
        status(initialError.empty()?L"Loading achievements...":initialError);
    }
    void refreshDpi() {
        const auto oldFont=font,oldHeading=headingFont;
        font=ui_style::createPixelFont(-scaled(window,ui_style::font::bodyPixels), FW_NORMAL, ui_style::font::bodyFace);
        headingFont=ui_style::createPixelFont(-scaled(window,ui_style::font::headingPixels), FW_SEMIBOLD, ui_style::font::bodyFace);
        for(HWND child=GetWindow(window,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT))
            SendMessageW(child,WM_SETFONT,reinterpret_cast<WPARAM>(font),FALSE);
        SendMessageW(control(IdMessageTitle),WM_SETFONT,reinterpret_cast<WPARAM>(headingFont),FALSE);
        if(oldFont)DeleteObject(oldFont);
        if(oldHeading)DeleteObject(oldHeading);
        SendMessageW(control(IdList),LB_SETITEMHEIGHT,0,scaled(window,38));
        SendMessageW(control(IdHistory),LB_SETITEMHEIGHT,0,scaled(window,62));
        refreshTheme();layout();
    }
    void layout() {
        dashboardView.layout();
        RECT r{};GetClientRect(window,&r);const int m=scaled(window,20),gap=scaled(window,12);
        const auto px = [&](int value) { return scaled(window, value); };
        const int width=std::max(1,static_cast<int>(r.right)-2*m),left=width*2/5;
        const int right=r.right-m, bottom=r.bottom-m;
        MoveWindow(control(IdLocal),m,px(10),px(146),px(38),TRUE);
        MoveWindow(control(IdOnline),m+px(152),px(10),px(112),px(38),TRUE);
        MoveWindow(control(IdHelp),right-px(84),px(10),px(84),px(38),TRUE);
        for (int id : {IdRecent,IdWeb}) MoveWindow(control(id),right-px(244),px(10),px(152),px(38),TRUE);
        const bool narrow = width < px(594);
        const int playerTop = px(narrow ? 106 : 60);
        int x = right;
        const auto action = [&](int id, int w) {
            x -= px(w);
            MoveWindow(control(id),x,playerTop,px(w),px(38),TRUE);
            x -= px(8);
        };
        action(IdLogin,86);
        action(IdActivate,132);
        action(IdAddPlayer,116);
        action(IdEditPlayer,66);
        MoveWindow(control(IdPlayer),m,px(60),narrow ? width : std::max(1,x-m),px(320),TRUE);
        MoveWindow(control(IdPlayerStatus),m,playerTop+px(44),width,px(42),TRUE);
        const int cabinetTop = px(narrow ? 106 : 60);
        MoveWindow(control(IdCabinetStatus),m,px(60),narrow ? width : std::max(1,width-px(326)),px(44),TRUE);
        MoveWindow(control(IdPaired),right-px(318),cabinetTop,px(146),px(38),TRUE);
        MoveWindow(control(IdPair),right-px(164),cabinetTop,px(164),px(38),TRUE);
        MoveWindow(control(IdGuests),m,cabinetTop+px(48),px(154),px(38),TRUE);
        MoveWindow(control(IdLocalScan),m+px(162),cabinetTop+px(48),px(190),px(38),TRUE);
        const int heading = playerTop + px(98);
        achievementTitle = {m,heading,right-px(120),heading+px(36)};
        MoveWindow(control(IdReload),right-px(106),heading,px(106),px(36),TRUE);
        const int filters = heading + px(44);
        MoveWindow(control(IdHistory),m,filters,width,std::max(1,bottom-filters),TRUE);
        const int filterWidth = std::min(px(252),width*2/5);
        MoveWindow(control(IdProfile),m,filters,std::max(1,width-filterWidth-gap),px(300),TRUE);
        MoveWindow(control(IdFilter),right-filterWidth,filters,filterWidth,px(300),TRUE);

        badgeArea={m,bottom-px(84),right,bottom};
        const int badgeButton = right-px(234);
        MoveWindow(control(IdBadgeStatus),m+px(16),badgeArea.top+px(34),
                   std::max(1,badgeButton-m-px(28)),px(44),TRUE);
        MoveWindow(control(IdBadges),badgeButton,badgeArea.top+px(22),px(218),px(40),TRUE);
        const int top=filters+px(46), end=badgeArea.top-gap;
        MoveWindow(control(IdList),m,top,left,std::max(1,end-top),TRUE);
        tool_chrome::roundChildWindow(control(IdList),ui_style::surface_style::actionCorner);
        preview={m+left+gap,top,right,end};
        updatePresentation();
        InvalidateRect(window,nullptr,FALSE);
    }
    bool canDownloadBadges() const {
        return artworkAction && !downloading && !refreshWork.busy() && !catalogue.gameId.empty();
    }
    void updatePresentation() {
        if(!control(IdStatus))return;
        if (dashboardView.ready) { publishDashboard(); return; }
        const bool busy=refreshWork.busy();
        const bool pending=pairState==KIKI_IC_CODE || pairState==KIKI_IC_PENDING;
        const bool ready=!pairing.busy() && !pending && !readingMode;
        auto show=[&](int id, bool visible) {
            const auto hwnd=control(id);
            if (((GetWindowLongPtrW(hwnd,GWL_STYLE)&WS_VISIBLE)!=0)!=visible)
                ShowWindow(hwnd,visible ? SW_SHOWNA : SW_HIDE);
        };
        for(int id : {IdPlayer,IdEditPlayer,IdAddPlayer,IdActivate,IdLogin,IdPlayerStatus}) show(id,!online);
        for(int id : {IdPair,IdPaired,IdCabinetStatus,IdWeb}) show(id,online);
        for(int id : {IdProfile,IdFilter,IdList,IdBadges,IdBadgeStatus,IdStatus}) show(id,!showingReports());
        show(IdRecent,!online && hasPlayerTools);
        show(IdHistory,showingReports() && !reports.empty());
        show(IdGuests,online && hasPlayerTools && !connectedId.empty() && !pending);
        show(IdLocalScan,online && !context.players.empty() && !pending);
        EnableWindow(control(IdGuests),ready);
        EnableWindow(control(IdLocal),ready && online);
        EnableWindow(control(IdOnline),ready && !online && cabinetPath);
        EnableWindow(control(IdRecent),ready && (history || !playerUuid.empty()));
        EnableWindow(control(IdReload),online || history ? ready : !busy);
        tool_chrome::setTextIfChanged(control(IdRecent),history ? L"Achievements" : L"Recent games");
        const bool active = !playerUuid.empty() && playerUuid == context.activePlayer;
        const bool selected = playerAction && !busy && !playerUuid.empty();
        EnableWindow(control(IdEditPlayer),selected);
        EnableWindow(control(IdAddPlayer),playerAction && !busy);
        EnableWindow(control(IdActivate),selected && !active);
        EnableWindow(control(IdLogin),selected);
        EnableWindow(control(IdPair),cabinetPath && !pairing.busy() && pairState != KIKI_IC_CODE);
        EnableWindow(control(IdPaired),cabinetPath && !pairing.busy());
        tool_chrome::setTextIfChanged(control(IdCabinetStatus),cabinetResult.c_str());
        const wchar_t* primary = L"Connect cabinet";
        const wchar_t* secondary = L"Log in";
#ifdef KIKI_IC_CONNECT
        if (connectedId.empty()) secondary = L"With approval";
        else primary = L"Manage";
#endif
        tool_chrome::setTextIfChanged(control(IdPair),pairState == KIKI_IC_PENDING ? L"Accept" : primary);
        tool_chrome::setTextIfChanged(control(IdPaired),pairState == KIKI_IC_PENDING ? L"Decline" :
            pairState == KIKI_IC_CODE ? L"Cancel" : secondary);
        tool_chrome::setTextIfChanged(control(IdActivate),active ? L"Default" : L"Set as default");
        tool_chrome::setTextIfChanged(control(IdPlayerStatus),!playerResult.empty() ? playerResult.c_str() :
            context.players.empty() ? L"Local players stay on this PC. Kiki IC starts fresh and cannot import local progress." :
            L"Local scores and achievements stay on this PC. They cannot be shared with Kiki IC.");
        if (showingReports()) {
            show(IdMessageTitle,false);
            InvalidateRect(window,nullptr,FALSE);
            return;
        }
        EnableWindow(control(IdBadges),canDownloadBadges());
        const auto found = badgeResults.find(catalogue.gameId);
        const std::wstring summary = badges.installed ? std::to_wstring(badges.installed) + L" of " +
            std::to_wstring(badges.total) + L" badges available offline." : L"Get missing images or import a ZIP.";
        tool_chrome::setTextIfChanged(control(IdBadgeStatus),found != badgeResults.end() ? found->second.c_str() :
            catalogue.gameId.empty() ? L"Choose a game to get its badges." : summary.c_str());
        tool_chrome::setTextIfChanged(control(IdBadges),downloading ? L"Working..." :
            badges.installed ? L"Manage badges" : L"Download Stern badges");
        messageVisible=busy || !refreshError.empty() || index<0;
        std::wstring heading,information;
        if (!progressLoaded && !playerUuid.empty())
            information=L"No saved progress yet. Refresh after playing.";
        if(busy) {
            heading=L"Loading achievements";
            information=L"Reading achievement catalogues and the selected player's saved progress.";
        } else if(!refreshError.empty()) {
            heading=L"Achievements could not be loaded";
            information=refreshError+L"\nChoose Refresh to try again.";
        } else if(index<0) {
            if(entries().empty()) {
                heading=L"No achievement catalogue available";
                information=L"Choose another game or use Refresh to reload the catalogues.";
            } else if(filter==1) {
                heading=L"No earned achievements yet";
                information=L"No earned achievements are recorded for this player and game. Choose All achievements to browse, or refresh after playing.";
            } else if(filter==2) {
                heading=L"No remaining achievements";
                information=L"Choose All achievements to browse the full catalogue.";
            } else {
                heading=L"Choose an achievement";
                information=L"Select an achievement from the list to see its details.";
            }
        }
        if(context.players.empty() && !busy && refreshError.empty() && !entries().empty())
            information=L"Add a player to track earned achievements.";
        SetWindowTextW(control(IdStatus),information.c_str());
        SetWindowTextW(control(IdMessageTitle),heading.c_str());
        show(IdMessageTitle,messageVisible);
        const bool compact = preview.bottom-preview.top < scaled(window,320);
        const int inset = scaled(window,compact ? 12 : 24);
        RECT area=preview;InflateRect(&area,-inset,-inset);
        const int width=std::max(1,static_cast<int>(area.right-area.left));
        HDC dc=GetDC(window);
        const auto old=SelectObject(dc,font);
        auto measure=[&](const std::wstring &text,HFONT face) {
            SelectObject(dc,face);RECT bounds{0,0,width,0};
            DrawTextW(dc,text.c_str(),-1,&bounds,DT_CENTER|DT_WORDBREAK|DT_CALCRECT|DT_NOPREFIX);
            return static_cast<int>(bounds.bottom);
        };
        const int textHeight=measure(information,font),headingHeight=messageVisible?measure(heading,headingFont):0;
        SelectObject(dc,old);ReleaseDC(window,dc);
        const int gap=scaled(window,compact ? 8 : 16),spinnerSize=scaled(window,36);
        const int total=textHeight+(messageVisible?headingHeight+gap:0)+(busy?spinnerSize+gap:0);
        int y=area.top+(messageVisible?std::max(0,(static_cast<int>(area.bottom-area.top)-total)/2):0);
        spinnerBounds={};
        if(busy) {
            const int x=area.left+(width-spinnerSize)/2;
            spinnerBounds={x,y,x+spinnerSize,y+spinnerSize};y+=spinnerSize+gap;
        }
        if(messageVisible) {MoveWindow(control(IdMessageTitle),area.left,y,width,headingHeight,TRUE);y+=headingHeight+gap;}
        MoveWindow(control(IdStatus),area.left,y,width,textHeight,TRUE);
        detailArea=area;
        if (textHeight) detailArea.top=y+textHeight+gap;
        InvalidateRect(window,&preview,FALSE);
        InvalidateRect(window,&achievementTitle,FALSE);
        InvalidateRect(window,&badgeArea,FALSE);
    }
    void animateSpinner() {
        if(!refreshWork.busy())return;
        spinnerFrame=(spinnerFrame+1)%12;
        if(IsWindowVisible(window))InvalidateRect(window,&spinnerBounds,FALSE);
    }
    void drawSpinner(HDC dc) const {
        const int cx=(spinnerBounds.left+spinnerBounds.right)/2,cy=(spinnerBounds.top+spinnerBounds.bottom)/2;
        const auto oldPen=SelectObject(dc,GetStockObject(NULL_PEN));
        for(int dot=0;dot<12;++dot) {
            const double angle=dot*6.283185307/12;
            const int strength=12-(spinnerFrame-dot+12)%12;
            const auto brush=CreateSolidBrush(tool_theme::blendColor(palette.panel, palette.accent, strength, 12));
            const auto oldBrush=SelectObject(dc,brush);
            const int x=cx+static_cast<int>(std::cos(angle)*scaled(window,13)),y=cy+static_cast<int>(std::sin(angle)*scaled(window,13));
            const int radius=std::max(1,scaled(window,2));
            Ellipse(dc,x-radius,y-radius,x+radius+1,y+radius+1);
            SelectObject(dc,oldBrush);DeleteObject(brush);
        }
        SelectObject(dc,oldPen);
    }
    void drawListItem(const DRAWITEMSTRUCT *item) {
        if(item->itemID>=visibleEntries.size())return;
        const bool selected=(item->itemState&ODS_SELECTED)!=0;
        const auto rowColor=selected ? tool_theme::blendColor(palette.panel,palette.accent,1,6) : palette.panel;
        const auto fill=CreateSolidBrush(rowColor);
        FillRect(item->hDC,&item->rcItem,fill);DeleteObject(fill);
        const auto &row=visibleEntries[item->itemID];
        const bool completed=row.marker==Marker::Earned;
        const int cx=item->rcItem.left+scaled(window,22),cy=(item->rcItem.top+item->rcItem.bottom)/2,radius=scaled(window,7);
        const auto indicatorPen=CreatePen(PS_SOLID,std::max(1,scaled(window,2)),completed?palette.accent:palette.muted);
        const auto previousPen=SelectObject(item->hDC,indicatorPen);
        const auto indicatorBrush=CreateSolidBrush(palette.accent);
        const auto previousBrush=SelectObject(item->hDC,completed?indicatorBrush:GetStockObject(HOLLOW_BRUSH));
        if(row.marker==Marker::Pending) {
            const int half=scaled(window,5),cap=scaled(window,6),neck=scaled(window,4);
            const POINT glass[]={{cx-half,cy-radius},{cx-half,cy-neck},{cx+half,cy+neck},{cx+half,cy+radius},
                                 {cx-half,cy+radius},{cx-half,cy+neck},{cx+half,cy-neck},{cx+half,cy-radius}};
            Polyline(item->hDC,glass,8);
            for(int y:{cy-radius,cy+radius}) {
                MoveToEx(item->hDC,cx-cap,y,nullptr);
                LineTo(item->hDC,cx+cap,y);
            }
        }
        else if(completed || progressLoaded)Ellipse(item->hDC,cx-radius,cy-radius,cx+radius,cy+radius);
        else {MoveToEx(item->hDC,cx-scaled(window,4),cy,nullptr);LineTo(item->hDC,cx+scaled(window,4),cy);}
        if(completed){
            const auto checkPen=CreatePen(PS_SOLID,std::max(1,scaled(window,2)),palette.background);
            SelectObject(item->hDC,checkPen);
            MoveToEx(item->hDC,cx-scaled(window,4),cy,nullptr);LineTo(item->hDC,cx-scaled(window,1),cy+scaled(window,3));LineTo(item->hDC,cx+scaled(window,4),cy-scaled(window,3));
            SelectObject(item->hDC,indicatorPen);DeleteObject(checkPen);
        }
        SelectObject(item->hDC,previousPen);SelectObject(item->hDC,previousBrush);DeleteObject(indicatorPen);DeleteObject(indicatorBrush);
        RECT textRect=item->rcItem;textRect.left+=scaled(window,42);textRect.right-=scaled(window,10)+themed_list_box::contentInset(item->hwndItem);
        SetBkMode(item->hDC,TRANSPARENT);SetTextColor(item->hDC,palette.text);
        auto old=SelectObject(item->hDC,font);
        ui_style::drawLabel(item->hDC,textRect,GetDpiForWindow(window),row.title,
                            rowColor,palette.text,ui_style::surface_style::secondary);
        if(selected) {
            RECT mark=item->rcItem;mark.right=mark.left+scaled(window,3);
            InflateRect(&mark,0,-scaled(window,5));
            auto brush=CreateSolidBrush(palette.accent);FillRect(item->hDC,&mark,brush);DeleteObject(brush);
        }
        if(item->itemState&ODS_FOCUS)DrawFocusRect(item->hDC,&textRect);
        SelectObject(item->hDC,old);
    }
    void paint() {
        if (dashboardView.ready) { ValidateRect(window,nullptr); return; }
        tool_chrome::paintBuffered(window,[&](HDC dc,const RECT &r){
            FillRect(dc,&r,background);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,palette.text);auto old=SelectObject(dc,headingFont);
            const auto dpi = GetDpiForWindow(window);
            const auto px = [&](int value) { return scaled(window, value); };
            if (showingReports()) {
                const auto heading = online && !ownerLabel.empty() ? ownerLabel : std::wstring(L"Recent games");
                RECT title=achievementTitle;
                if (online && ownerPortrait) {
                    Gdiplus::Graphics graphics(dc);
                    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                    const int side=px(36);
                    graphics.DrawImage(ownerPortrait.get(),static_cast<int>(title.left),static_cast<int>(title.top),side,side);
                    title.left+=side+px(10);
                }
                const auto available=static_cast<int>(title.right-title.left);
                title.right=title.left+std::min(available,std::max(px(185),available/2));
                ui_style::drawLabel(dc,title,dpi,heading,palette.background,palette.text,
                                    ui_style::surface_style::launchpad::heading,true);
                RECT status=achievementTitle;
                status.left=title.right+px(8);
                if (!reports.empty() && status.right>status.left)
                    ui_style::drawLabel(dc,status,dpi,reportStatus,palette.background,palette.muted,ui_style::surface_style::secondary);
                if (reports.empty()) {
                    RECT area{achievementTitle.left,achievementTitle.bottom+px(8),r.right-px(20),r.bottom-px(20)};
                    ui_style::drawPanel(dc,area,dpi,palette.background,palette.panel,palette.edge,px(16));
                    InflateRect(&area,-px(24),-px(20));
                    const auto hint = !reportStatus.empty() ? reportStatus :
                        online && connectedId.empty() ? L"Connect a cabinet to view your Kiki IC results." :
                        L"Scores will appear when the game reports them.";
                    SetTextColor(dc,palette.muted);
                    SelectObject(dc,font);
                    DrawTextW(dc,hint.c_str(),-1,&area,DT_CENTER|DT_WORDBREAK|DT_NOPREFIX);
                }
                SelectObject(dc,old);
                return;
            }
            RECT title = achievementTitle;
            title.right = title.left + px(178);
            ui_style::drawLabel(dc,title,dpi,L"Achievements",palette.background,palette.text,
                                ui_style::surface_style::launchpad::heading,true);
            SelectObject(dc,font);
            if (!refreshWork.busy() && !entries().empty() && refreshError.empty()) {
                RECT summary = achievementTitle;
                summary.left = title.right + px(8);
                const bool showProgress = progressLoaded && availableCount>0;
                const auto label = showProgress ? std::to_wstring(earnedCount) + L" of " + std::to_wstring(availableCount) + L" earned"
                                                : std::to_wstring(entries().size()) + L" total";
                ui_style::drawLabel(dc,summary,dpi,label,palette.background,palette.muted,ui_style::surface_style::secondary);
                if (showProgress && summary.right-summary.left >= px(260)) {
                    RECT bar{summary.left+px(168),summary.top+px(16),
                             std::min(summary.right,summary.left+px(368)),summary.top+px(21)};
                    const auto previous = SetDCBrushColor(dc,palette.edge);
                    const auto brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
                    FillRect(dc,&bar,brush);
                    bar.right = bar.left + MulDiv(bar.right-bar.left,earnedCount,availableCount);
                    SetDCBrushColor(dc,palette.accent);
                    FillRect(dc,&bar,brush);
                    SetDCBrushColor(dc,previous);
                }
            }
            ui_style::drawPanel(dc,badgeArea,dpi,palette.background,palette.panel,palette.edge,px(16));
            RECT label{badgeArea.left+px(16),badgeArea.top+px(6),badgeArea.right-px(246),badgeArea.top+px(32)};
            ui_style::drawLabel(dc,label,dpi,badgeTitle(),palette.panel,palette.text,
                                ui_style::surface_style::secondary,true);
            ui_style::drawPanel(dc, preview, GetDpiForWindow(window), palette.background,
                                palette.panel, palette.edge, scaled(window, 20));
            RECT area=detailArea;
            if(refreshWork.busy())drawSpinner(dc);
            if(!messageVisible && index>=0 && static_cast<size_t>(index)<entries().size()){
                const auto &entry=entries()[index];
                const auto heading=wide(achievementDisplayText(text(entry,"title")));
                const auto description=wide(achievementDisplayText(text(entry,"description")));
                const auto marker=markerFor(entry);
                std::wstring label;
                if(marker==Marker::Earned)label=L"Earned";
                else if(progressLoaded && marker==Marker::Available)label=L"Not earned yet";
                if(const auto *points=entry.find("points")){
                    if(!label.empty()) label+=L"  ·  ";
                    label+=wide(points->numberToken())+L" points";
                }
                const auto award=awards.find(text(entry,"key"));
                if(award!=awards.end() && award->second.earned) {
                    const auto date=recordedTimeText(award->second.earnedUnix);
                    if(!date.empty())label+=L"\n"+date;
                }
                auto measure=[&](const std::wstring &value,HFONT face){
                    SelectObject(dc,face);RECT measured{0,0,area.right-area.left,0};
                    DrawTextW(dc,value.c_str(),-1,&measured,DT_CENTER|DT_WORDBREAK|DT_CALCRECT|DT_NOPREFIX);
                    return static_cast<int>(measured.bottom);
                };
                const int headingHeight=measure(heading,headingFont),labelHeight=measure(label,font),descriptionHeight=measure(description,font);
                const int available=static_cast<int>(area.bottom-area.top);
                const int gap=scaled(window,available<scaled(window,280)?6:14);
                const int copyHeight=headingHeight+labelHeight+descriptionHeight+2*gap;
                // Reserve the description first. A small window can sacrifice the preview.
                const int side=std::min({scaled(window,140),static_cast<int>(area.right-area.left),
                                         available-copyHeight-gap});
                const bool showBadge=badge && side>=scaled(window,28);
                const int imageHeight=showBadge?side:0,imageGap=showBadge?gap:0;
                const int total=imageHeight+imageGap+copyHeight;
                int y=area.top+std::max(0,(static_cast<int>(area.bottom-area.top)-total)/2);
                const int saved=SaveDC(dc);IntersectClipRect(dc,area.left,area.top,area.right,area.bottom);
                if(showBadge){
                    Gdiplus::Graphics g(dc);g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                    const float factor=std::min(float(side)/std::max(1u,badge->GetWidth()),float(side)/std::max(1u,badge->GetHeight()));
                    const float width=badge->GetWidth()*factor,height=badge->GetHeight()*factor;
                    g.DrawImage(badge.get(),Gdiplus::RectF((area.left+area.right-width)/2.0f,y+(side-height)/2.0f,width,height));
                }
                y+=imageHeight+imageGap;
                auto draw=[&](const std::wstring &value,HFONT face,COLORREF color,int height){
                    SelectObject(dc,face);SetTextColor(dc,color);RECT bounds{area.left,y,area.right,y+height};
                    DrawTextW(dc,value.c_str(),-1,&bounds,DT_CENTER|DT_WORDBREAK|DT_NOPREFIX);y+=height+gap;
                };
                draw(heading,headingFont,palette.text,headingHeight);
                draw(label,font,marker==Marker::Earned?palette.accent:palette.muted,labelHeight);
                draw(description,font,palette.text,descriptionHeight);
                RestoreDC(dc,saved);
            }
            SelectObject(dc,old);
        });
    }

};
namespace {
LRESULT CALLBACK procedure(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
    auto *c=reinterpret_cast<View::Impl*>(GetWindowLongPtrW(w,GWLP_USERDATA));
    if(msg==WM_NCCREATE){c=static_cast<View::Impl*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);c->window=w;SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(c));return TRUE;}
    if(!c)return DefWindowProcW(w,msg,wp,lp);
    switch(msg){
    case WM_CREATE:c->create();return 0;
    case WM_DESTROY:c->dashboardView.shutdown();return 0;
    case dashboard::failed:c->nativeFallback();return 0;
    case dashboard::dispatch:c->handleDashboardMessage();return 0;
    case WM_TIMER:
        if (wp==dashboard::startTimer) {
            if (!c->dashboardView.ready) c->nativeFallback();
            return 0;
        }
        if (wp==dashboard::captureTimer) {
            if (c->dashboardView.keys.listening()) {
                c->dashboardView.keys.stop();
                c->dashboardView.error("Capture timed out. Select the key box to try again.");
            }
            return 0;
        }
        if (wp==dashboard::assetTimer) {
            c->dashboardView.serviceAssets(c->cachedCatalogues,c->context.artwork,c->library,c->artworkRoot);
            return 0;
        }
        if (wp==5) {
            if (c->dashboardView.ready && IsWindowVisible(w) &&
                c->pairState!=KIKI_IC_CODE && c->pairState!=KIKI_IC_PENDING) {
                if (!c->refreshWork.busy()) c->reload(false,false);
#ifdef KIKI_IC_MODE
                // VPX may have paused, re-paired or disconnected this PC.
                // Re-read the local mode and profile before asking for results.
                if (c->hasPlayerTools && !c->pairing.busy() && !c->guestMenuOpen)
                    c->requestPair(KIKI_IC_MODE,true);
                return 0;
#endif
            }
            c->refreshReports();
            return 0;
        }
        if (wp==6) {
            KillTimer(w,6);
            if (c->cabinetResult.rfind(L"Join code  ",0)==0) {
                c->cabinetResult=L"Open Invite players for the current code.";
                c->updatePresentation();
            }
            return 0;
        }
        if (wp==1) { c->finishReload(); return 0; }
        if (wp==2) { c->animateSpinner(); return 0; }
        if (wp==3) {
            c->finishPair();
            if (!c->pairing.busy()) c->dashboardView.resumeAction();
            return 0;
        }
        if (wp==4) {
            if (c->pairState==KIKI_IC_CODE || c->pairState==KIKI_IC_PENDING) c->requestPair(KIKI_IC_CHECK);
            return 0;
        }
        break;
    case WM_MOVE:c->dashboardView.updateTheme();break;
    case WM_SIZE:c->layout();return 0;
    case WM_DPICHANGED_AFTERPARENT:c->refreshDpi();return 0;
    case WM_COMMAND:c->command(LOWORD(wp),HIWORD(wp));return 0;
    case WM_PAINT:c->paint();return 0;
    case WM_ERASEBKGND:return 1;
    case WM_DRAWITEM: {
        const auto *item=reinterpret_cast<const DRAWITEMSTRUCT*>(lp);
        if(item->CtlType==ODT_COMBOBOX)tool_chrome::drawComboItem(item,c->theme());
        else if(item->CtlID==IdHistory)c->drawReport(item);
        else if(item->CtlType==ODT_LISTBOX)c->drawListItem(item);
        else if (item->CtlID == IdBadges) insider_artwork::drawDownload(*item,c->theme(),c->palette.panel,
            c->badges.complete(), c->badges.installed != 0);
        else if (item->CtlID == (c->online ? IdOnline : IdLocal)) {
            const auto &p=c->palette;
            tool_chrome::drawButton(item,c->theme(),{tool_theme::blendColor(p.panel,p.accent,1,5),p.accent,p.text},
                                     tool_chrome::Glyph::Label,false);
        } else if (item->itemState & ODS_DISABLED) {
            const auto &p = c->palette;
            const auto fill = tool_theme::blendColor(p.background,p.panel,1,2);
            tool_chrome::drawButton(item,c->theme(),{fill,p.edge,p.muted},tool_chrome::Glyph::Label,false);
        } else {
            auto theme = c->theme();
            if (dialog_chrome::hovered(item->hwndItem))
                theme.button = tool_theme::blendColor(theme.button,theme.accent,1,6);
            tool_chrome::drawStandardButton(item,theme,tool_chrome::HeaderButtons{0,0,0,c->online ? (c->connectedId.empty()?IdPair:IdPaired) : IdLogin});
        }
        return TRUE;
    }
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORLISTBOX:
        SetTextColor(reinterpret_cast<HDC>(wp),c->palette.text);
        SetBkColor(reinterpret_cast<HDC>(wp),c->palette.panel);
        return reinterpret_cast<LRESULT>(c->panel);
    case WM_CTLCOLORSTATIC: {
        HDC dc=reinterpret_cast<HDC>(wp);
        const int id=GetDlgCtrlID(reinterpret_cast<HWND>(lp));
        if (id==IdPlayerStatus || id==IdCabinetStatus) {
            SetTextColor(dc,id==IdCabinetStatus ? c->palette.text : c->playerResult.empty()?c->palette.muted:c->palette.accent);
            SetBkColor(dc,c->palette.background);
            return reinterpret_cast<LRESULT>(c->background);
        }
        SetTextColor(dc,id==IdMessageTitle?c->palette.text:id==IdStatus && !c->refreshError.empty()?tool_theme::kStatusText:c->palette.muted);
        SetBkColor(dc,c->palette.panel);
        return reinterpret_cast<LRESULT>(c->panel);
    }
    default:return DefWindowProcW(w,msg,wp,lp);
    }
    return DefWindowProcW(w,msg,wp,lp);
}
}
View::View():impl_(std::make_unique<Impl>()){}
View::~View(){
    impl_->dashboardView.shutdown();
    impl_->refreshWork.stop();
    if(impl_->window)DestroyWindow(impl_->window);
    impl_->ownerPortrait.reset();
    impl_->badge.reset();
    if(impl_->badgeStream)impl_->badgeStream->Release();
    if(impl_->gdiplusToken)Gdiplus::GdiplusShutdown(impl_->gdiplusToken);
    if(impl_->font)DeleteObject(impl_->font);
    if(impl_->headingFont)DeleteObject(impl_->headingFont);
    if(impl_->background)DeleteObject(impl_->background);
    if(impl_->panel)DeleteObject(impl_->panel);
}
bool View::initialize(HINSTANCE instance,HWND parent,const std::wstring &root,const std::wstring *state,const std::wstring *profile,std::wstring *error,const std::wstring &dataRoot){
    impl_->selectedState=state;impl_->selectedProfile=profile;
    impl_->library.useBundledCatalogues();
    impl_->library.setDataRoot(dataRoot);
    impl_->artworkRoot = dataRoot;
    impl_->library.initialize(root,instance,&impl_->initialError);
    WNDCLASSEXW cls{};cls.cbSize=sizeof(cls);cls.lpfnWndProc=procedure;cls.hInstance=instance;cls.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));cls.lpszClassName=kWindowClass;
    if(!RegisterClassExW(&cls)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS){if(error)*error=L"Could not register achievement viewer.";return false;}
    impl_->window=CreateWindowExW(WS_EX_CONTROLPARENT,kWindowClass,L"",WS_CHILD|WS_CLIPCHILDREN,0,0,10,10,parent,nullptr,instance,impl_.get());
    if(!impl_->window){if(error)*error=L"Could not create achievement viewer.";return false;}
    if(error)*error=impl_->initialError;
    return true;
}
void View::show(bool visible) {
    if (!impl_->window) return;
    const bool wasVisible=(GetWindowLongPtrW(impl_->window,GWL_STYLE)&WS_VISIBLE)!=0;
    if (!visible) { impl_->playerResult.clear(); KillTimer(impl_->window,5); }
    ShowWindow(impl_->window,visible?SW_SHOW:SW_HIDE);
    impl_->dashboardView.visible(visible);
    if (visible && !wasVisible) {
        if (impl_->gdiplusToken) impl_->dashboardView.start(impl_->window,impl_->artworkRoot);
        impl_->reload(false,true);
        // Refresh visible results even while a game is still running. The
        // upload worker has its own cadence and runs without this view.
        SetTimer(impl_->window,5,5000,nullptr);
#ifdef KIKI_IC_MODE
        if (!impl_->pairing.busy() && impl_->pairState != KIKI_IC_CODE && impl_->pairState != KIKI_IC_PENDING) {
            impl_->readingMode = !!impl_->cabinetPath;
            impl_->requestPair(KIKI_IC_MODE,true);
        }
#else
        if (impl_->online && impl_->pairState != KIKI_IC_CODE && impl_->pairState != KIKI_IC_PENDING)
            impl_->requestPair(KIKI_IC_PROFILE,true);
#endif
    }
}
void View::invitePlayers() {
#ifdef KIKI_IC_MODE
    if (impl_->window && impl_->pairState != KIKI_IC_CODE && impl_->pairState != KIKI_IC_PENDING)
        impl_->requestPair(KIKI_IC_INVITE);
#endif
}
void View::setCabinetHost(CabinetPath path, CabinetLogin login, CabinetPath vpxSettings) {
    impl_->cabinetPath=std::move(path);
    impl_->cabinetLogin=std::move(login);
    impl_->vpxSettings=std::move(vpxSettings);
}
void View::setPlayerAction(PlayerAction action) { impl_->playerAction=std::move(action); }
void View::setPlayerKeys(ReadKeys read, SaveKey save) {
    impl_->dashboardView.keys.read=std::move(read);
    impl_->dashboardView.keys.save=std::move(save);
}
bool View::editingText() const {
    return impl_->dashboardView.editing && IsWindowVisible(impl_->window) &&
           GetForegroundWindow()==GetAncestor(impl_->window,GA_ROOT);
}
void View::refreshPlayers() {
    if (impl_->window && (GetWindowLongPtrW(impl_->window,GWL_STYLE)&WS_VISIBLE)) impl_->reload(false,false);
}
void View::badgeStatus(const std::string &family, const std::wstring &message, bool running) {
    impl_->badgeResults[family]=message;
    impl_->downloading=running;
    if (!running) impl_->dashboardView.feedback(utf8(message));
    if (impl_->window) impl_->updatePresentation();
}
void View::layout(int x,int y,int w,int h){if(impl_->window)MoveWindow(impl_->window,x,y,std::max(1,w),std::max(1,h),TRUE);}
void View::setPalette(const Palette &p, COLORREF shellTop) {
    impl_->palette=p;
    impl_->dashboardView.setPalette(p,shellTop);
    impl_->refreshTheme();
}
HWND View::window()const{return impl_->window;}
bool View::confirmClose(){return true;}
void View::followSelectedGame() {
    if(impl_ && impl_->window) impl_->followSelectedGame();
}

void View::setContextProvider(std::function<ViewerContext()> provider){impl_->provider=std::move(provider);}
void View::setContextLoader(ContextRequest request){impl_->contextRequest=std::move(request);}
void View::setArtworkAction(ArtworkAction action) {
    impl_->artworkAction = std::move(action);
    if (impl_->window) impl_->updatePresentation();
}
void View::refreshArtwork() {
    if (impl_->window) {
        impl_->dashboardView.resetImages();
        impl_->badgeResults.clear();
        impl_->loadFields();
        impl_->reload(false, false);
    }
}
bool View::refreshing() const{return impl_->refreshWork.busy();}
void View::refresh(){if(impl_->window)impl_->reload(true);}
} // namespace kiki::native::achievements
