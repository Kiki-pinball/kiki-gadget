#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "platform/windows/style/ControlSurface.h"
#include "ScoresView.h"
#include "platform/windows/style/Style.h"
#include "../../../core/AsyncSnapshot.h"
#include "../PlayerToolbar.h"
#include "ScoreModel.h"
#include "ScoreHistory.h"
#include "platform/windows/dialogs/Notice.h"
#include <ctime>
#include "platform/windows/dialogs/TextInputStyle.h"
#include "../../../platform/windows/RecordedTime.h"
#include "../../workspace/shell/ToolWindowChrome.h"
#include "../../../platform/windows/PortableEnvironment.h"

#include <shlobj.h>
#include <windowsx.h>
#include <gdiplus.h>
#include <shlwapi.h>
#include <algorithm>
#include <map>

namespace ui_style = kiki::native::ui_style;

namespace kiki::native::scores {
namespace {
constexpr wchar_t kClass[] = L"KikiScoreCards";
constexpr int kPlayers = 7101, kRefresh = 7102;
constexpr int kStatus = 7103, kMessageTitle = 7104;
constexpr int kBack = 7105, kHistory = 7106;
constexpr int kCommunity = 7107, kModel = 7108, kReset = 7111, kRomReset = 7113;
std::string resource(HINSTANCE instance, const wchar_t *name) {
    const HRSRC found = FindResourceW(instance, name, MAKEINTRESOURCEW(10));
    if (!found) return {};
    const HGLOBAL loaded = LoadResource(instance, found);
    const auto *bytes = static_cast<const char *>(LockResource(loaded));
    return bytes ? std::string(bytes, SizeofResource(instance, found)) : std::string{};
}

}

struct View::Impl {
    HWND window = nullptr, players = nullptr, refresh = nullptr, back = nullptr, history = nullptr;
    HINSTANCE instance = nullptr;
    HFONT font = nullptr, heading = nullptr, dateFont = nullptr;
    HBRUSH background = nullptr, panel = nullptr;
    ULONG_PTR graphicsToken = 0;
    achievements::Palette palette;
    std::wstring root, status;
    achievements::ContextRequest provider;
    achievements::ViewerContext context;
    struct Snapshot {
        achievements::ViewerContext context;
        std::vector<Game> games;
        std::vector<HistoryEntry> history;
        std::string player;
        unsigned failed = 0;
    };
    kiki::AsyncSnapshot<Snapshot> refreshWork;
    CommunityOpen communityOpen;
    std::function<void()> romReset;
    std::wstring actionStatus;
    bool loaded = false, quietRefresh = false;
    int selectedGame = -1, focusedGame = 0;
    std::vector<HistoryEntry> entries;
    std::wstring historyText;
    std::shared_ptr<HistoryArchive> archive = std::make_shared<HistoryArchive>();
    bool readFailed = false;
    unsigned failedRecords = 0;
    int spinnerFrame = 0;
    RECT spinnerBounds{};
    bool feedbackVisible = false;

    std::string player;
    std::vector<Game> games;
    struct Logo {
        IStream *stream = nullptr;
        std::unique_ptr<Gdiplus::Image> image;
        ~Logo() { image.reset(); if (stream) stream->Release(); }
    };
    std::map<std::string, std::unique_ptr<Logo>> logos;
    int scroll = 0, maximum = 0, columns = 1, cardWidth = 260, cardHeight = 310;
    bool scrollHovered = false, scrollDragging = false;
    int scrollDragOffset = 0;
    int scale(int value) const { return tool_chrome::scaled(window, value); }
    tool_theme::Theme theme() const {
        return {palette.background,palette.panel,palette.panel,palette.edge,
                palette.accent,palette.edge,palette.panel,palette.text,palette.muted};
    }
    RECT scrollTrack() const {
        RECT area{}; GetClientRect(window,&area);
        return {area.right-scale(22),scale(12),area.right-scale(4),
                std::max(scale(13),static_cast<int>(area.bottom)-scale(12))};
    }
    RECT scrollThumb() const {
        RECT thumb=scrollTrack(),area{};GetClientRect(window,&area);
        const int trackHeight=thumb.bottom-thumb.top;
        const int page=std::max(1,static_cast<int>(area.bottom)-scale(96));
        const int height=std::clamp(static_cast<int>(static_cast<long long>(trackHeight)*page/(maximum+page)),
                                   std::min(trackHeight,scale(40)),trackHeight);
        thumb.top+=static_cast<int>(static_cast<long long>(trackHeight-height)*scroll/std::max(1,maximum));
        thumb.bottom=thumb.top+height;
        return thumb;
    }
    ~Impl() {
        refreshWork.stop();
        if (window) DestroyWindow(window);
        logos.clear();
        if (graphicsToken) Gdiplus::GdiplusShutdown(graphicsToken);
        if (font) DeleteObject(font);
        if (heading) DeleteObject(heading);
        if (dateFont) DeleteObject(dateFont);
        if (background) DeleteObject(background);
        if (panel) DeleteObject(panel);
    }
    void fonts() {
        const auto oldFont=font,oldHeading=heading,oldDate=dateFont;
        font = ui_style::createPixelFont(-scale(ui_style::font::bodyPixels), FW_NORMAL, ui_style::font::bodyFace);
        heading = ui_style::createPixelFont(-scale(ui_style::font::headingPixels), FW_SEMIBOLD, ui_style::font::bodyFace);
        dateFont=ui_style::createPixelFont(-scale(ui_style::font::captionPixels), FW_NORMAL, ui_style::font::bodyFace);
        SendMessageW(players, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        SendMessageW(refresh, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        SendMessageW(GetDlgItem(window,kStatus), WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        SendMessageW(GetDlgItem(window,kMessageTitle), WM_SETFONT, reinterpret_cast<WPARAM>(heading), FALSE);
        if(oldFont)DeleteObject(oldFont);
        if(oldHeading)DeleteObject(oldHeading);
        if(oldDate)DeleteObject(oldDate);
        tool_chrome::applyComboTheme(players,theme());
        for(int id:{kModel,kReset,kRomReset}) SendMessageW(GetDlgItem(window,id),WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
        for(HWND control : {back,history,GetDlgItem(window,kCommunity)}) SendMessageW(control,WM_SETFONT,reinterpret_cast<WPARAM>(font),TRUE);
    }
    void arrange() {
        RECT area{}; GetClientRect(window, &area);
        area.right-=scale(22);
        launchpad::layoutPlayerToolbar(window,players,refresh);
        MoveWindow(GetDlgItem(window,kCommunity),scale(216),scale(14),scale(138),scale(34),TRUE);
        const int width = std::max(1, static_cast<int>(area.right)-scale(40));
        columns = std::max(1, (width+scale(18))/(scale(260)+scale(18)));
        cardWidth = (width-scale(18)*(columns-1))/columns;
        cardHeight = scale(366);
        const int rows = (static_cast<int>(games.size())+columns-1)/columns;
        const int content = rows*(cardHeight+scale(18));
        maximum = std::max(0, content-std::max(1,static_cast<int>(area.bottom)-scale(96)));
        scroll = std::clamp(scroll,0,maximum);
        ShowWindow(back,selectedGame>=0?SW_SHOW:SW_HIDE);
        ShowWindow(history,selectedGame>=0?SW_SHOW:SW_HIDE);
        MoveWindow(back,scale(20),scale(10),scale(128),scale(36),TRUE);
        for(int id:{kModel,kReset,kRomReset}) ShowWindow(GetDlgItem(window,id),selectedGame>=0?SW_SHOW:SW_HIDE);
        MoveWindow(GetDlgItem(window,kModel),scale(20),scale(140),scale(85),scale(180),TRUE);
        int x=20,y=184;
        for(const auto item:{std::pair<int,int>{kReset,160},{kRomReset,175}}) {
            if(scale(x+item.second)>area.right-scale(20) && x>20){x=20;y+=42;}
            MoveWindow(GetDlgItem(window,item.first),scale(x),scale(y),scale(item.second),scale(34),TRUE);x+=item.second+10;
        }
        const int transcriptTop=y+44;
        text_input_style::place(history,scale(20),scale(transcriptTop),std::max(1,static_cast<int>(area.right)-scale(40)),
                               std::max(1,static_cast<int>(area.bottom)-scale(transcriptTop+20)));
        updateFeedback();
    }
    void setHistoryText(const std::wstring &text) {
        if(text==historyText) return;
        historyText=text;SetWindowTextW(history,text.c_str());
    }
    // The model combo lists the classes in ScoreModel.h order; Premium/LE when unset.
    size_t selectedModelClass() const {
        const auto selected=SendMessageW(GetDlgItem(window,kModel),CB_GETCURSEL,0,0);
        return selected>=0 && static_cast<size_t>(selected)<kModelClassCount?static_cast<size_t>(selected):1;
    }
    void updateHistory() {
        if(selectedGame<0 || static_cast<size_t>(selectedGame)>=games.size()) return;
        const auto warning=failedRecords?L"Some score records could not be read. Showing available history; choose Refresh to retry.\r\n\r\n":L"";
        const auto modelClass=selectedModelClass();
        const auto best=games[selectedGame].scores[modelClass];
        setHistoryText(actionStatus+(actionStatus.empty()?L"":L"\r\n\r\n")+L"Local best ("+modelClassLabel(modelClass)+L"): "+scoreText(best)+
            L"\r\nReset local best keeps your full transcript. Manage automatic sharing and rescind results in Community.\r\n\r\n"+
            warning+scoreHistoryTranscript(games[selectedGame].id,entries));
    }
    void openGame(int index) {
        actionStatus.clear();selectedGame=index;focusedGame=std::max(0,index);
        updateHistory();
        arrange();InvalidateRect(window,nullptr,FALSE);
        SetFocus(index>=0?history:window);
    }
    bool hasScores() const {
        return std::any_of(games.begin(),games.end(),[](const auto &game) {
            return std::any_of(game.scores.begin(),game.scores.end(),[](const auto &score){return score.has_value();});
        });
    }
    void updateFeedback() {
        const HWND message = GetDlgItem(window,kStatus), title = GetDlgItem(window,kMessageTitle);
        if (!message || !title || !font || !heading) return;
        const bool busy = refreshWork.busy() && !quietRefresh;
        std::wstring caption;
        if (busy) caption=L"Loading high scores";
        else if (readFailed || (failedRecords && !hasScores())) caption=L"High scores could not be loaded";
        else if (player.empty()) caption=L"No player selected";
        else if (!hasScores()) caption=L"No high scores yet";
        feedbackVisible=busy || readFailed || player.empty() || (failedRecords && !hasScores());
        SetWindowTextW(title,caption.c_str());SetWindowTextW(message,status.c_str());
        ShowWindow(title,feedbackVisible && selectedGame<0?SW_SHOW:SW_HIDE);
        ShowWindow(message,selectedGame<0?SW_SHOW:SW_HIDE);
        RECT area{};GetClientRect(window,&area);
        area.left=scale(32);area.right-=scale(32);area.top=scale(96);area.bottom-=scale(24);
        const int width=std::max(1,static_cast<int>(area.right-area.left));
        HDC dc=GetDC(window);const auto old=SelectObject(dc,font);
        const auto measure=[&](const std::wstring &text,HFONT face) {
            SelectObject(dc,face);RECT bounds{0,0,width,0};
            DrawTextW(dc,text.c_str(),-1,&bounds,DT_CENTER|DT_WORDBREAK|DT_CALCRECT|DT_NOPREFIX);
            return static_cast<int>(bounds.bottom);
        };
        const int textHeight=measure(status,font),titleHeight=feedbackVisible?measure(caption,heading):0;
        SelectObject(dc,old);ReleaseDC(window,dc);
        const int gap=scale(16),side=scale(32);
        const int total=textHeight+(feedbackVisible?titleHeight+gap:0)+(busy?side+gap:0);
        int y=feedbackVisible?area.top+std::max(0,(static_cast<int>(area.bottom-area.top)-total)/2):scale(55);
        spinnerBounds={};
        if (busy) {
            const int x=area.left+(width-side)/2;
            spinnerBounds={x,y,x+side,y+side};y+=side+gap;
        }
        if (feedbackVisible) {MoveWindow(title,area.left,y,width,titleHeight,TRUE);y+=titleHeight+gap;}
        MoveWindow(message,area.left,y,width,feedbackVisible?textHeight:scale(38),TRUE);
        InvalidateRect(window,nullptr,FALSE);
    }
    void reload(bool choices, bool quiet = false) {
        quietRefresh=quiet;
        readFailed=false;
        auto contextWork = choices && provider ? provider() :
            achievements::ContextWork([snapshot = context](const auto &) { return snapshot; });
        const auto selected = choices ? std::string() : player;
        refreshWork.request([contextWork = std::move(contextWork), selected,
                             catalogue = games, path = root, archive = archive](const auto &cancel) mutable {
            Snapshot result;
            result.context = contextWork(cancel);
            result.player = selected.empty() ? result.context.selectedPlayer : selected;
            if (result.player.empty()) result.player = result.context.activePlayer;
            result.games = std::move(catalogue);
            if (!cancel.load()) {
                std::vector<HistorySource> sources;
                for(const auto &source:result.context.games) sources.push_back({utf8(source.profile),source.statePath});
                const auto historyRoot=std::filesystem::path(path)/L"history";
                result.failed=archive->collect(historyRoot,sources,cancel);
                result.failed+=loadScoreHistory(historyRoot,result.player,&result.history);
                result.failed+=personalBests(path,result.player,result.history,&result.games);
            }
            return result;
        });
        if(!quiet) {
            status = L"Reading saved personal bests and completed games for the selected player...";
            if(selectedGame>=0) setHistoryText(L"Loading this player's score history...");
        }
        updateFeedback();
        SetTimer(window, 1, 20, nullptr);
        if (!quiet && IsWindowVisible(window)) SetTimer(window, 2, 80, nullptr);
        InvalidateRect(window, nullptr, FALSE);
    }
    void finishReload() {
        try {
            if (auto result = refreshWork.take()) {
                bool samePlayers = context.players.size() == result->context.players.size();
                for (size_t i = 0; samePlayers && i < context.players.size(); ++i)
                    samePlayers = context.players[i].uuid == result->context.players[i].uuid &&
                                  context.players[i].name == result->context.players[i].name;
                const bool playerChanged = player != result->player;
                context = std::move(result->context);
                player = std::move(result->player);
                if (!loaded || !samePlayers || playerChanged) {
                    SendMessageW(players, WM_SETREDRAW, FALSE, 0);
                    SendMessageW(players, CB_RESETCONTENT, 0, 0);
                    int selected = -1;
                    for (size_t i = 0; i < context.players.size(); ++i) {
                        SendMessageW(players, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(context.players[i].name.c_str()));
                        if (context.players[i].uuid == player) selected = static_cast<int>(i);
                    }
                    if (context.players.empty()) {
                        SendMessageW(players, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"No players yet"));
                        selected = 0;
                    }
                    SendMessageW(players, CB_SETCURSEL, selected, 0);
                    EnableWindow(players, !context.players.empty());
                    SendMessageW(players, WM_SETREDRAW, TRUE, 0);
                    InvalidateRect(players, nullptr, FALSE);
                }
                bool changed = !loaded || playerChanged || games.size() != result->games.size();
                for (size_t i=0; !changed && i<games.size(); ++i)
                    changed = games[i].scores != result->games[i].scores || games[i].achievedUnix != result->games[i].achievedUnix;
                games = std::move(result->games);
                entries = std::move(result->history);
                const auto previousStatus = status;
                failedRecords=result->failed;
                updateHistory();
                status = result->failed ? hasScores()
                    ? L"Some scores could not be read. Showing available scores. Try Refresh."
                    : L"Saved score records could not be read. Choose Refresh to try again."
                    : player.empty() ? L"Add a player in Insider Connected to start recording scores."
                    : !hasScores() ? L"No personal bests have been recorded for this player yet. Finish a game, then choose Refresh."
                    : L"Choose a game for daily history across models and versions. Community sharing is optional.";
                loaded = true;
                if (changed || previousStatus != status) {
                    arrange();
                    InvalidateRect(window, nullptr, FALSE);
                }
            }
        } catch (const std::exception &) {
            readFailed=true;
            status = L"Scores could not be refreshed. Choose Refresh to try again.";
            if(selectedGame>=0) setHistoryText(status);
            InvalidateRect(window, nullptr, FALSE);
        }
        if (!refreshWork.busy()) {
            KillTimer(window, 1);KillTimer(window, 2);updateFeedback();
        }
    }
    Gdiplus::Image *logo(const Game &game) {
        const auto found=logos.find(game.logo);
        if(found!=logos.end()) return found->second->image.get();
        auto value=std::make_unique<Logo>();
        const auto bytes=resource(instance,wide(game.logo).c_str());
        if(!bytes.empty()) {
            value->stream=SHCreateMemStream(reinterpret_cast<const BYTE *>(bytes.data()),static_cast<UINT>(bytes.size()));
            if(value->stream) {
                value->image.reset(Gdiplus::Image::FromStream(value->stream));
                if(value->image && value->image->GetLastStatus()!=Gdiplus::Ok) value->image.reset();
            }
        }
        auto *image=value->image.get(); logos.emplace(game.logo,std::move(value)); return image;
    }
    void draw(HDC dc, const RECT &area) {
            FillRect(dc,&area,background); SetBkMode(dc,TRANSPARENT);
            auto old=SelectObject(dc,heading); SetTextColor(dc,palette.text);
            RECT title{scale(20),scale(12),scale(200),scale(49)};
            const UINT dpi = GetDpiForWindow(window);
            if(selectedGame<0) ui_style::drawLabel(dc, title, dpi, L"High Scores",
                palette.background, palette.text, ui_style::surface_style::launchpad::heading, true);
            else if(static_cast<size_t>(selectedGame)<games.size()) {
                RECT name{scale(20),scale(65),area.right-scale(28),scale(101)};
                const auto label=wide(games[selectedGame].name);
                ui_style::drawLabel(dc, name, dpi, label, palette.background, palette.text,
                                    ui_style::surface_style::launchpad::heading, true);
                SelectObject(dc,font);SetTextColor(dc,palette.muted);
                RECT note{scale(20),scale(106),area.right-scale(28),scale(132)};
                DrawTextW(dc,L"All models and versions  \u00b7  Newest first  \u00b7  Times on this PC",-1,&note,DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
                SelectObject(dc,old);return;
            }
            SelectObject(dc,font);
            if (feedbackVisible) {
                if (refreshWork.busy()) {
                    Gdiplus::Graphics graphics(dc);graphics.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
                    const auto color=[](COLORREF c){return Gdiplus::Color(255,GetRValue(c),GetGValue(c),GetBValue(c));};
                    Gdiplus::Pen track(color(palette.edge),static_cast<float>(scale(3)));
                    Gdiplus::Pen spinner(color(tool_theme::kStatusText),static_cast<float>(scale(3)));
                    const int inset=scale(3),side=spinnerBounds.right-spinnerBounds.left-2*inset;
                    graphics.DrawEllipse(&track,spinnerBounds.left+inset,spinnerBounds.top+inset,side,side);
                    graphics.DrawArc(&spinner,spinnerBounds.left+inset,spinnerBounds.top+inset,side,side,
                                     static_cast<float>(spinnerFrame*30),250.0f);
                }
                SelectObject(dc,old);return;
            }
            const int saved=SaveDC(dc);
            IntersectClipRect(dc,0,scale(94),area.right,area.bottom);
            for(size_t i=0;i<games.size();++i) {
                const int x=scale(20)+static_cast<int>(i%columns)*(cardWidth+scale(18));
                const int y=scale(96)+static_cast<int>(i/columns)*(cardHeight+scale(18))-scroll;
                if(y+cardHeight<scale(94) || y>area.bottom) continue;
                const bool focused = GetFocus()==window && static_cast<int>(i)==focusedGame;
                ui_style::drawPanel(dc, {x,y,x+cardWidth,y+cardHeight}, dpi, palette.background,
                                    palette.panel, focused ? palette.accent : palette.edge,
                                    scale(22), focused ? scale(2) : 1);
                if(auto *image=logo(games[i])) {
                    const float width=static_cast<float>(cardWidth-scale(44)),height=static_cast<float>(scale(120));
                    const float ratio=std::min(width/image->GetWidth(),height/image->GetHeight());
                    const float iw=image->GetWidth()*ratio,ih=image->GetHeight()*ratio;
                    Gdiplus::Graphics graphics(dc);
                    graphics.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
                    graphics.DrawImage(image,x+(cardWidth-iw)/2.0f,y+scale(20)+(height-ih)/2.0f,iw,ih);
                }
                SetTextColor(dc,palette.text);
                RECT name{x+scale(16),y+scale(145),x+cardWidth-scale(16),y+scale(179)};
                const auto label=wide(games[i].name);
                ui_style::drawLabel(dc, name, dpi, label, palette.panel, palette.text,
                                    ui_style::surface_style::item, true, DWRITE_TEXT_ALIGNMENT_CENTER);
                for(size_t m=0;m<kModelClassCount;++m) {
                    const auto text=modelClassLabel(m)+L": "+scoreText(games[i].scores[m]);
                    SetTextColor(dc,games[i].scores[m] ? palette.text : palette.muted);
                    RECT line{x+scale(16),y+scale(189+static_cast<int>(m)*46),x+cardWidth-scale(16),y+scale(213+static_cast<int>(m)*46)};
                    DrawTextW(dc,text.c_str(),-1,&line,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
                    if(games[i].scores[m]) {
                        const auto date=recordedTimeText(games[i].achievedUnix[m]);
                        SelectObject(dc,dateFont);SetTextColor(dc,palette.muted);
                        RECT when{x+scale(12),line.bottom,x+cardWidth-scale(12),line.bottom+scale(18)};
                        DrawTextW(dc,date.c_str(),-1,&when,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
                        SelectObject(dc,font);
                    }
                }
                SelectObject(dc,dateFont);SetTextColor(dc,palette.accent);
                RECT historyLink{x+scale(16),y+scale(337),x+cardWidth-scale(16),y+scale(360)};
                DrawTextW(dc,L"View daily history  \u2192",-1,&historyLink,DT_CENTER|DT_VCENTER|DT_SINGLELINE|DT_NOPREFIX);
                SelectObject(dc,font);
            }
            RestoreDC(dc,saved);SelectObject(dc,old);
            if(maximum>0) {
                const RECT track=scrollTrack(),thumb=scrollThumb();
                const int inset=scale(scrollHovered||scrollDragging?3:5),railWidth=scale(4);
                const auto oldPen=SelectObject(dc,GetStockObject(NULL_PEN));
                auto rail=CreateSolidBrush(palette.panel);
                auto handle=CreateSolidBrush(scrollHovered||scrollDragging?palette.accent:palette.muted);
                const auto oldBrush=SelectObject(dc,rail);
                const int x=(track.left+track.right-railWidth)/2;
                RoundRect(dc,x,track.top,x+railWidth,track.bottom,railWidth,railWidth);
                SelectObject(dc,handle);
                const int width=thumb.right-thumb.left-2*inset;
                RoundRect(dc,thumb.left+inset,thumb.top,thumb.right-inset,thumb.bottom,width,width);
                SelectObject(dc,oldBrush);SelectObject(dc,oldPen);DeleteObject(rail);DeleteObject(handle);
            }
    }
    void paint() {
        tool_chrome::paintBuffered(window,[&](HDC dc,const RECT &area) { draw(dc,area); });
    }
    static LRESULT CALLBACK procedure(HWND window,UINT message,WPARAM wp,LPARAM lp) {
        auto *self=reinterpret_cast<Impl *>(GetWindowLongPtrW(window,GWLP_USERDATA));
        if(message==WM_NCCREATE) {
            self=static_cast<Impl *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
            self->window=window;SetWindowLongPtrW(window,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));
        }
        if(!self) return DefWindowProcW(window,message,wp,lp);
        switch(message) {
        case WM_SIZE:self->arrange();return 0;
        case WM_TIMER:
            if(wp==1){self->finishReload();return 0;}
            if(wp==3 && !self->refreshWork.busy()){self->reload(true,true);return 0;}
            if(wp==2 && self->refreshWork.busy() && IsWindowVisible(window)) {
                self->spinnerFrame=(self->spinnerFrame+1)%12;
                InvalidateRect(window,&self->spinnerBounds,FALSE);
            }
            return 0;
        case WM_PAINT:self->paint();return 0;
        case WM_PRINTCLIENT: { RECT area{};GetClientRect(window,&area);self->draw(reinterpret_cast<HDC>(wp),area);return 0; }
        case WM_DPICHANGED_AFTERPARENT:if(self->scrollDragging)ReleaseCapture();self->scrollDragging=false;self->fonts();self->arrange();InvalidateRect(window,nullptr,FALSE);return 0;
        case WM_ERASEBKGND:return 1;
        case WM_DRAWITEM: {
            const auto *item=reinterpret_cast<const DRAWITEMSTRUCT *>(lp);
            if(item && item->CtlType==ODT_COMBOBOX)tool_chrome::drawComboItem(item,self->theme());
            else if(item && item->CtlType==ODT_BUTTON)tool_chrome::drawStandardButton(item,self->theme(),{});
            return TRUE;
        }
        case WM_LBUTTONDOWN: {
            SetFocus(window);
            const POINT point{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            const RECT track=self->scrollTrack(),thumb=self->scrollThumb();
            if(self->maximum>0 && PtInRect(&track,point)) {
                if(PtInRect(&thumb,point)) {
                    self->scrollDragging=true;self->scrollDragOffset=point.y-thumb.top;SetCapture(window);
                    InvalidateRect(window,&track,FALSE);
                } else SendMessageW(window,WM_VSCROLL,point.y<thumb.top?SB_PAGEUP:SB_PAGEDOWN,0);
            } else if(self->selectedGame<0 && !self->feedbackVisible && point.y>=self->scale(96)) {
                for(size_t i=0;i<self->games.size();++i) {
                    const int x=self->scale(20)+static_cast<int>(i%self->columns)*(self->cardWidth+self->scale(18));
                    const int y=self->scale(96)+static_cast<int>(i/self->columns)*(self->cardHeight+self->scale(18))-self->scroll;
                    RECT card{x,y,x+self->cardWidth,y+self->cardHeight};
                    if(PtInRect(&card,point)){self->openGame(static_cast<int>(i));break;}
                }
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            const POINT point{GET_X_LPARAM(lp),GET_Y_LPARAM(lp)};
            const RECT track=self->scrollTrack();
            const bool hovered=self->maximum>0 && PtInRect(&track,point);
            if(hovered!=self->scrollHovered){self->scrollHovered=hovered;InvalidateRect(window,&track,FALSE);}
            TRACKMOUSEEVENT tracking{sizeof(tracking),TME_LEAVE,window,0};TrackMouseEvent(&tracking);
            if(self->scrollDragging) {
                const RECT thumb=self->scrollThumb();
                const int travel=track.bottom-track.top-(thumb.bottom-thumb.top);
                const int offset=std::clamp<int>(point.y-track.top-self->scrollDragOffset,0,std::max(0,travel));
                self->scroll=static_cast<int>(static_cast<long long>(offset)*self->maximum/std::max(1,travel));
                InvalidateRect(window,nullptr,FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP:if(self->scrollDragging)ReleaseCapture();return 0;
        case WM_CAPTURECHANGED:self->scrollDragging=false;InvalidateRect(window,nullptr,FALSE);return 0;
        case WM_MOUSELEAVE:self->scrollHovered=false;InvalidateRect(window,nullptr,FALSE);return 0;
        case WM_KEYDOWN:
            if(wp==VK_ESCAPE && self->selectedGame>=0){self->openGame(-1);return 0;}
            if(wp==VK_RETURN && self->selectedGame<0 && !self->feedbackVisible && !self->games.empty()) {
                self->openGame(self->focusedGame);return 0;
            }
            if(self->selectedGame<0 && !self->games.empty() && (wp==VK_LEFT || wp==VK_RIGHT || wp==VK_UP || wp==VK_DOWN)) {
                const int delta=wp==VK_LEFT?-1:wp==VK_RIGHT?1:wp==VK_UP?-self->columns:self->columns;
                self->focusedGame=std::clamp(self->focusedGame+delta,0,static_cast<int>(self->games.size())-1);
                RECT area{};GetClientRect(window,&area);
                const int top=(self->focusedGame/self->columns)*(self->cardHeight+self->scale(18));
                if(top<self->scroll) self->scroll=top;
                else if(top+self->cardHeight>self->scroll+area.bottom-self->scale(96))
                    self->scroll=std::min(self->maximum,top+self->cardHeight-static_cast<int>(area.bottom)+self->scale(96));
                InvalidateRect(window,nullptr,FALSE);return 0;
            }
            switch(wp) {
            case VK_UP:SendMessageW(window,WM_VSCROLL,SB_LINEUP,0);return 0;
            case VK_DOWN:SendMessageW(window,WM_VSCROLL,SB_LINEDOWN,0);return 0;
            case VK_PRIOR:SendMessageW(window,WM_VSCROLL,SB_PAGEUP,0);return 0;
            case VK_NEXT:SendMessageW(window,WM_VSCROLL,SB_PAGEDOWN,0);return 0;
            case VK_HOME:SendMessageW(window,WM_VSCROLL,SB_TOP,0);return 0;
            case VK_END:SendMessageW(window,WM_VSCROLL,SB_BOTTOM,0);return 0;
            }
            break;
        case WM_GETDLGCODE:return DLGC_WANTARROWS;
        case WM_COMMAND:
            if(LOWORD(wp)==kModel && HIWORD(wp)==CBN_SELCHANGE){self->actionStatus.clear();self->updateHistory();return 0;}
            if(LOWORD(wp)==kRomReset && self->romReset){self->romReset();return 0;}
            if(LOWORD(wp)==kReset && self->selectedGame>=0) {
                const auto modelClass=self->selectedModelClass();
                const auto game=self->games[self->selectedGame].id;
                if(LOWORD(wp)==kReset) {
                    if(notice::show(window,L"Reset this player's local personal best for the selected game and model class? Full history and your shared score will remain. Future play-mode games establish a new best.",L"Reset local best",MB_YESNO|MB_ICONQUESTION)!=IDYES)return 0;
                    self->actionStatus=resetPersonalBest(self->root,self->player,game,modelClass,static_cast<uint64_t>(std::time(nullptr)))?
                        L"Local best reset. Your history is preserved.":L"Could not save the reset. Please retry.";
                    self->reload(false);return 0;
                }
            }
            if(LOWORD(wp)==kCommunity && self->communityOpen) {
                std::wstring name;
                for(const auto &entry:self->context.players)if(entry.uuid==self->player)name=entry.name;
                self->communityOpen(self->player,name,self->games);return 0;
            }
            if(LOWORD(wp)==kBack){self->openGame(-1);return 0;}
            if(LOWORD(wp)==kRefresh) {self->reload(true);return 0;}
            if(LOWORD(wp)==kPlayers && HIWORD(wp)==CBN_SELCHANGE) {
                const auto index=SendMessageW(self->players,CB_GETCURSEL,0,0);
                if(index>=0 && static_cast<size_t>(index)<self->context.players.size()) {
                    self->player=self->context.players[index].uuid;
                    self->entries.clear();
                    self->setHistoryText(L"Loading this player\u2019s score history...");
                    for (auto &game : self->games) { game.scores = {}; game.achievedUnix = {}; }
                    self->status = L"Loading scores...";
                    if(self->context.selectPlayer)self->context.selectPlayer(self->player);
                    self->reload(false);
                }
                return 0;
            }
            break;
        case WM_MOUSEWHEEL:
            self->scroll=std::clamp(self->scroll-GET_WHEEL_DELTA_WPARAM(wp)*self->scale(72)/WHEEL_DELTA,0,self->maximum);
            self->arrange();InvalidateRect(window,nullptr,FALSE);return 0;
        case WM_VSCROLL: {
            int delta=0;
            switch(LOWORD(wp)) {
            case SB_LINEUP:delta=-self->scale(40);break;case SB_LINEDOWN:delta=self->scale(40);break;
            case SB_PAGEUP:delta=-self->cardHeight;break;case SB_PAGEDOWN:delta=self->cardHeight;break;
            case SB_TOP:self->scroll=0;break;
            case SB_BOTTOM:self->scroll=self->maximum;break;
            }
            self->scroll=std::clamp(self->scroll+delta,0,self->maximum);self->arrange();InvalidateRect(window,nullptr,FALSE);return 0;
        }
        case WM_CTLCOLORSTATIC:
            if(reinterpret_cast<HWND>(lp)==self->history) {
                SetBkColor(reinterpret_cast<HDC>(wp),self->palette.panel);SetTextColor(reinterpret_cast<HDC>(wp),self->palette.text);
                return reinterpret_cast<LRESULT>(self->panel);
            }
            SetBkColor(reinterpret_cast<HDC>(wp),self->palette.background);
            SetTextColor(reinterpret_cast<HDC>(wp),GetDlgCtrlID(reinterpret_cast<HWND>(lp))==kStatus?tool_theme::kStatusText:self->palette.text);
            return reinterpret_cast<LRESULT>(self->background);
        case WM_CTLCOLORLISTBOX:case WM_CTLCOLOREDIT:
            SetBkColor(reinterpret_cast<HDC>(wp),self->palette.panel);SetTextColor(reinterpret_cast<HDC>(wp),self->palette.text);
            return reinterpret_cast<LRESULT>(self->panel);
        case WM_NCDESTROY:self->window=nullptr;break;
        }
        return DefWindowProcW(window,message,wp,lp);
    }
};

View::View():impl_(std::make_unique<Impl>()) {}
View::~View()=default;
bool View::initialize(HINSTANCE instance,HWND parent,const std::wstring &root,
                     achievements::ContextRequest provider,std::wstring *error) {
    impl_->instance=instance;impl_->root=root;impl_->provider=std::move(provider);
    if(!parseCatalogue(resource(instance,L"KIKI_SCORE_CATALOGUE"),&impl_->games)) {
        if(error)*error=L"The built-in score game catalogue could not be read.";
        return false;
    }
    Gdiplus::GdiplusStartupInput graphics;
    if(Gdiplus::GdiplusStartup(&impl_->graphicsToken,&graphics,nullptr)!=Gdiplus::Ok) return false;
    WNDCLASSW cls{};cls.hInstance=instance;cls.lpfnWndProc=Impl::procedure;cls.lpszClassName=kClass;cls.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
    if(!RegisterClassW(&cls) && GetLastError()!=ERROR_CLASS_ALREADY_EXISTS) return false;
    impl_->background=CreateSolidBrush(impl_->palette.background);
    if(!CreateWindowExW(0,kClass,L"",WS_CHILD|WS_CLIPCHILDREN|WS_TABSTOP,
        0,0,1,1,parent,nullptr,instance,impl_.get())) return false;
    impl_->players=CreateWindowExW(0,L"COMBOBOX",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL,
        0,0,1,1,impl_->window,reinterpret_cast<HMENU>(kPlayers),instance,nullptr);
    impl_->refresh=CreateWindowExW(0,L"BUTTON",L"Refresh",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,
        0,0,1,1,impl_->window,reinterpret_cast<HMENU>(kRefresh),instance,nullptr);
    impl_->back=CreateWindowExW(0,L"BUTTON",L"All games",WS_CHILD|WS_TABSTOP|BS_OWNERDRAW,
        0,0,1,1,impl_->window,reinterpret_cast<HMENU>(kBack),instance,nullptr);
    CreateWindowExW(0,L"BUTTON",L"Community",WS_CHILD|WS_TABSTOP|BS_OWNERDRAW,
        0,0,1,1,impl_->window,reinterpret_cast<HMENU>(kCommunity),instance,nullptr);
    for(const auto &item:{std::pair<int,const wchar_t *>{kReset,L"Reset local best"},{kRomReset,L"ROM score reset..."}})
        CreateWindowExW(0,L"BUTTON",item.second,WS_CHILD|WS_TABSTOP|BS_OWNERDRAW,0,0,1,1,impl_->window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(item.first)),instance,nullptr);
    for(int id:{kModel}) {
        auto combo=CreateWindowExW(0,L"COMBOBOX",L"",WS_CHILD|WS_TABSTOP|CBS_DROPDOWNLIST|CBS_OWNERDRAWFIXED|CBS_HASSTRINGS|WS_VSCROLL,
            0,0,1,1,impl_->window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),instance,nullptr);
        tool_chrome::applyComboTheme(combo,impl_->theme());
    }
    for(size_t m=0;m<kModelClassCount;++m) {
        const auto label=modelClassLabel(m);
        SendMessageW(GetDlgItem(impl_->window,kModel),CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
    }
    SendMessageW(GetDlgItem(impl_->window,kModel),CB_SETCURSEL,1,0);
    impl_->history=CreateWindowExW(0,L"EDIT",L"",WS_CHILD|WS_TABSTOP|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_VSCROLL,
        0,0,1,1,impl_->window,reinterpret_cast<HMENU>(kHistory),instance,nullptr);
    text_input_style::apply(impl_->history);text_input_style::useSlimScrollBar(impl_->history);
    text_input_style::setTheme(impl_->history,impl_->theme());
    SendMessageW(impl_->history,EM_SETLIMITTEXT,16*1024*1024,0);
    // Collection also runs while another page is open. Existing runtime logs
    // provide catch-up after Gadget restarts; no network operation is involved.
    SetTimer(impl_->window,3,30000,nullptr);
    for (int id : {kStatus,kMessageTitle})
        CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE|SS_CENTER|SS_NOPREFIX,
            0,0,1,1,impl_->window,reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),instance,nullptr);
    impl_->panel=CreateSolidBrush(impl_->palette.panel);
    impl_->fonts();impl_->status=L"Loading scores...";return true;
}
void View::show(bool visible) {if(impl_->window){const bool wasVisible=(GetWindowLongPtrW(impl_->window,GWL_STYLE)&WS_VISIBLE)!=0;
    ShowWindow(impl_->window,visible?SW_SHOW:SW_HIDE);if(visible&&!wasVisible)impl_->reload(true);
    if (!visible) KillTimer(impl_->window,2);}}
void View::layout(int x,int y,int width,int height){if(impl_->window)MoveWindow(impl_->window,x,y,width,height,TRUE);}
void View::setPalette(const achievements::Palette &palette) {
    impl_->palette=palette;
    if(impl_->background)DeleteObject(impl_->background);
    if(impl_->panel)DeleteObject(impl_->panel);
    impl_->background=CreateSolidBrush(palette.background);
    impl_->panel=CreateSolidBrush(palette.panel);
    tool_chrome::applyComboTheme(impl_->players,impl_->theme());
    text_input_style::setTheme(impl_->history,impl_->theme());
    if(impl_->window)RedrawWindow(impl_->window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
}
bool View::refreshing() const{return impl_->refreshWork.busy();}
void View::refresh(){if(impl_->window)impl_->reload(true);}
HWND View::window() const{return impl_->window;}
void View::setRomReset(std::function<void()> reset) { impl_->romReset=std::move(reset); }
void View::setCommunity(CommunityOpen open) {
    impl_->communityOpen=std::move(open);
    ShowWindow(GetDlgItem(impl_->window,kCommunity),impl_->communityOpen?SW_SHOW:SW_HIDE);
}

}  // namespace kiki::native::scores
