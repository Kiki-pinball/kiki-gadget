#pragma once

#include <algorithm>
#include "core/ProductEdition.h"
#include "modules/updates/availability/UpdatePreview.h"
#include "modules/launchpad/dashboard/GuidedSetupAura.h"
#include "modules/workspace/shell/ToolWindowChrome.h"
#include "platform/windows/style/ControlSurface.h"
#include "platform/windows/style/Surface2D.h"
#include <cmath>

namespace kiki::gadget_app::update_preview {
namespace model = native::update_preview;
namespace theme = native::tool_theme;
namespace chrome = native::tool_chrome;
namespace style = native::ui_style::surface_style;
using namespace model;

constexpr int Width=832;
constexpr int Install=100, SleepItem=1100;
enum Control { Fold=2100, Options, Refresh, Close, Apply, ApplyAll, Cross, Preview };
constexpr int rowHeight(int i) { return runtime(i) || i==Group ? style::nestedRow : style::mainRow; }
inline int top(int i,const Model &model) {
    int y=93+style::header;
    for(int j : model.order) {
        if(i==j) break;
        if(model.visible(j)) y+=rowHeight(j);
    }
    return y;
}
inline int tableBottom(const Model &model) { return top(Vpx,model)+rowHeight(Vpx); }
inline int footerTop(const Model &model) { return tableBottom(model)+26; }
inline int logicalHeight(const Model &model) { return footerTop(model)+81; }
inline std::wstring amount(int value) {
    wchar_t buffer[32]{};
    if(value>=10240) swprintf_s(buffer,L"%.2f GB",value/10240.0);
    else swprintf_s(buffer,L"%.1f MB",value/10.0);
    return buffer;
}
inline std::wstring updates(int n) {
    return std::to_wstring(n)+(n==1?L" update":L" updates");
}
inline std::wstring displayFile(std::wstring file) {
    // No parent folder, credentials or query strings in the checklist.
    if (auto i=file.find_first_of(L"?#");i!=file.npos) file.resize(i);
    if (auto i=file.find_last_of(L"/\\");i!=file.npos) file.erase(0,i+1);
    for(auto &c:file)if(c<32)c=L' ';
    if (file.size()>55) file=file.substr(0,29)+L"\u2026"+file.substr(file.size()-22);
    return file;
}
inline std::wstring transferAmount(std::uint64_t bytes) {
    if(bytes<1024)return std::to_wstring(bytes)+L" B";
    wchar_t buffer[32]{};
    if(bytes<1048576)swprintf_s(buffer,L"%.1f KB",bytes/1024.0);
    else swprintf_s(buffer,L"%.1f MB",bytes/1048576.0);
    return buffer;
}

inline std::wstring offerSummary(const Model &model,int count) {
    const int optional=model.optionalCount();
    if(!optional)return updates(count);
    const auto label=std::to_wstring(optional)+(optional==1?L" optional runtime":L" optional runtimes");
    return count==optional?label:updates(count-optional)+L"  \u00b7  "+label;
}

// All native controls share this surface. Drawing in logical units keeps the
// text, hit targets and focus rectangles aligned at fractional Windows scales.
class View : public native::ui_style::Surface2D {
    theme::Theme t;
    const style::Colors colors;
    const Model &m;
    COLORREF bg,well,selected,accent,edge,green,amber,red,featured;
    int hover;
    COLORREF mix(COLORREF a,COLORREF b,int bPercent) const {
        return theme::blendColor(a,b,bPercent,100);
    }
    void mark(int x,int y,int row,bool pause) {
        int state=m.mark(row,pause);
        bool enabled=m.canToggle(row,pause);
        COLORREF fill=state?(pause?amber:accent):well;
        box(x,y-10,20,20,fill,5,state?fill:(enabled?t.muted:edge));
        if(state==1) {
            line(x+5,y,x+9,y+4,well,2.5f);
            line(x+9,y+4,x+16,y-4,well,2.5f);
        } else if(state==2) line(x+5,y,x+15,y,well,2.6f);
    }
    void glyph(int row,int y,COLORREF ink) {
        if(row==Gadget) {
            if (!m.canToggle(row,false)) {
                box(84,y-12,24,24,ink,6);
                text(96,y,L"K",16,well,true,DWRITE_TEXT_ALIGNMENT_CENTER);
            }
        } else if(row==Plugin) {
            box(89,y-5,14,12,well,4,ink);
            line(87,y-5,105,y-5,ink);line(96,y+7,96,y+11,ink);
            for(int x:{92,100}) line(x,y-10,x,y-5,ink);
        } else if(row==Group) {
            line(86,y-5,96,y-10,ink);line(96,y-10,106,y-5,ink);
            for(int dy:{-5,0,5}) {line(86,y+dy,96,y+dy+5,ink);line(96,y+dy+5,106,y+dy,ink);}
        } else if(row==Vpx) {
            line(93,y-10,99,y-10,ink);line(93,y-10,89,y+10,ink);
            line(99,y-10,103,y+10,ink);line(89,y+10,103,y+10,ink);
            line(93,y+4,96,y+7,ink);line(99,y+4,96,y+7,ink);
            ellipse(94,y-6,4,4,ink,1.6f);
        }
    }
    void row(int i) {
        const bool child=runtime(i),blocked=m.blocked(i),group=i==Group;
        const int y=top(i,m),h=rowHeight(i),cy=y+h/2,x=child?75:25;
        const bool current=!m.canToggle(i,true) && !m.canToggle(i,false);
        const auto dim=[&](COLORREF c){return current?mix(well,t.muted,68):blocked?mix(well,c,43):c;};
        const auto &item=m.items[i];
        if(group)box(25,y+1,782,h-1,colors.group);
        if(m.selected(i)||(hover==Install+i&&m.canToggle(i,false)))
            box(x,y+1,671-x,h-1,hover==Install+i?t.buttonPressed:selected);
        if(hover==SleepItem+i&&!current)box(673,y+1,134,h-1,t.buttonPressed);
        if(child){
            line(55,y,55,i==m.order[m.order.size()-2]?cy:y+h,edge);
            line(55,cy,74,cy,edge);
        }else glyph(i,cy,dim(accent));
        mark(child?86:45,cy,i,false);
        if(!m.firstInstall(i))mark(724,cy,i,true);
        if(i!=Group&&item.snooze&&m.available(i))
            text(753,cy,std::to_wstring(item.snooze)+L" left",13,amber,true);
        if(group&&m.mark(i,true)==2)text(753,cy,L"Some",13,amber,true);
        text(child?121:118,cy,item.name,child?style::value:style::item,dim(t.text),!child,
             DWRITE_TEXT_ALIGNMENT_LEADING,child?230:236,13);
        if(group){
            const auto n=m.count(false,true);
            if(n)text(214,cy,blocked?L"Requires plugin":std::to_wstring(m.count(true,true))+
                L" of "+std::to_wstring(n)+L" selected",14,t.muted);
            const auto label=n?offerSummary(m,n):m.checking?L"Checking...":
                !item.status.empty()?item.status:m.partial?L"See details":L"No updates";
            text(363,cy,label,15,n||m.partial||m.checking||!item.status.empty()?t.muted:mix(well,green,72),true);
            const int d=m.expanded?1:-1;
            line(633,cy-2*d,639,cy+3*d,t.text,2);line(639,cy+3*d,645,cy-2*d,t.text,2);
        }else{
            if(m.available(i)){
                // The arrow follows the installed label: a version is wider than a build number.
                // Both labels shrink before they can reach the size column.
                constexpr int widest=90,smallest=11;
                const auto from=m.installedLabel(i);
                const int fromSize=m.firstInstall(i)?13:16;
                const int measured=int(std::ceil(native::ui_style::controlRenderer().textWidth(from,float(fromSize),true)));
                const int span=std::max(m.firstInstall(i)?88:i==Vpx?42:i==Gadget?56:74,std::min(measured,widest)+6);
                text(363,cy,from,fromSize,m.firstInstall(i)?dim(t.muted):dim(red),true,
                     DWRITE_TEXT_ALIGNMENT_LEADING,widest,smallest);
                text(378+span,cy,L"\u2192",18,dim(t.muted),false,DWRITE_TEXT_ALIGNMENT_CENTER);
                text(397+span,cy,item.offered,16,dim(green),true,DWRITE_TEXT_ALIGNMENT_LEADING,widest,smallest);
            }else{
                const auto label=m.checking?L"Checking...":item.status.empty()?L"No updates":item.status;
                text(363,cy,label,16,!m.checking&&(item.status.empty()||item.status.find(L"No updates")!=std::wstring::npos)?mix(well,green,72):t.muted,true);
            }
            text(648,cy,m.available(i)&&item.tenthsMB?amount(item.tenthsMB):i==Stern&&m.paired()?L"Included":L"\u2014",15,dim(t.muted),false,DWRITE_TEXT_ALIGNMENT_TRAILING);
        }
        const int start=child&&i!=Stern?121:25;
        box(start,y,807-start,1,edge);
    }
    void button(int y,int id,int x,int w,const wchar_t *caption) {
        const bool primary=id==ApplyAll;
        const bool enabled=!m.applying()&&(id==Close||(primary?m.canUpdateAll():m.count(true)>0));
        const COLORREF fill=!enabled?well:primary?featured:colors.button;
        const auto ink=!enabled?mix(well,t.muted,64):primary?well:t.text;
        action(x,y,w,caption,fill,primary&&enabled?fill:enabled&&id==Apply?accent:edge,
               ink,enabled&&hover==id,primary?12:0);
        if(primary){
            line(x+29,y+13,x+29,y+25,ink,2);
            line(x+24,y+20,x+29,y+25,ink,2);line(x+29,y+25,x+34,y+20,ink,2);
            line(x+22,y+26,x+22,y+30,ink);line(x+22,y+30,x+36,y+30,ink);line(x+36,y+30,x+36,y+26,ink);
        }
    }
public:
    View(ID2D1RenderTarget &target, IDWriteFactory &write,const theme::Theme &palette,const Model &model,int hoverId,COLORREF action)
        :Surface2D(target,write),t(palette),colors(style::colors(palette)),m(model),hover(hoverId){
        bg=colors.bottom;well=colors.well;selected=colors.selected;edge=colors.line;
        t.text=colors.text;t.muted=colors.muted;accent=colors.accent;
        green=colors.green;red=colors.red;amber=colors.snooze;featured=action;
    }
    void spinner(ULONGLONG tick) {
        for(int i=0;i<10;++i) {
            const double angle=(int((tick/80)%10)-i)*0.6283185307;
            ellipse(34.5f+12*float(std::cos(angle)),36.5f+12*float(std::sin(angle)),
                    5,5,mix(colors.top,accent,100-9*i));
        }
    }
    void activity(){
        const auto &p=m.progress;
        const auto fraction=p.fraction();
        const auto name=displayFile(p.file);
        const auto detail=m.checking ? (p.empty()?L"Checking installed versions":p.phase) :
            name.empty()?L"Keep Gadget open until this finishes.":name;
        text(66,27,m.checking?L"Checking for updates":p.phase,21,t.text,true,
             DWRITE_TEXT_ALIGNMENT_LEADING,610,15);
        text(66,55,detail,15,t.muted,false,DWRITE_TEXT_ALIGNMENT_LEADING,450,12);
        if (fraction<0) return;
        const auto percent=int(fraction*100);
        text(748,27,std::to_wstring(percent)+L"%",20,accent,true,DWRITE_TEXT_ALIGNMENT_TRAILING);
        std::wstring amount;
        if(p.totalFiles)amount=std::to_wstring(p.files)+L" of "+std::to_wstring(p.totalFiles)+L" files";
        else if(p.totalBytes)amount=transferAmount(p.bytes)+L" of "+transferAmount(p.totalBytes);
        text(748,55,amount,15,t.text,false,DWRITE_TEXT_ALIGNMENT_TRAILING,222,12);
        box(26,74,780,7,edge,3.5f);
        if(fraction>0)box(26,74,std::max(3.f,float(780*fraction)),7,accent,3.5f);
    }
    void idleHeader(int count,int asleep){
        text(26,34,L"Choose updates",style::title,t.text,true);
        std::wstring status=m.checking?L"Checking installed versions...":count?offerSummary(m,count)+L" available  \u00b7  "+amount(m.size(true)):m.partial?L"Some updates could not be checked":L"Everything is up to date";
        if(asleep)status+=L"  \u00b7  "+std::to_wstring(asleep)+L" snoozed";
        text(m.alert()?56:28,67,status,16,count||m.partial||m.checking?t.muted:green);
        text(794,67,L"Snooze alerts for 3 launches",style::secondary,t.muted,false,DWRITE_TEXT_ALIGNMENT_TRAILING);
        ellipse(579,59,16,16,amber);
        ellipse(583,56,14,14,mix(colors.top,bg,9));
    }
    void draw(bool saved){
        background(Width,logicalHeight(m),colors);
        const int count=m.count(),asleep=m.count(false,false,true);
        if(m.checking||m.applying())activity();
        else idleHeader(count,asleep);
        if(hover==Cross)box(772,12,38,38,t.buttonPressed,8);
        line(784,24,798,38,t.text);line(798,24,784,38,t.text);
        box(style::margin,93,Width-2*style::margin,tableBottom(m)-93,well,11,edge);
        text(55,112,L"INSTALL",style::label,t.muted,true,DWRITE_TEXT_ALIGNMENT_CENTER);text(108,112,L"COMPONENT",style::label,t.muted,true);
        text(363,112,L"VERSION",style::label,t.muted,true);text(648,112,L"SIZE",style::label,t.muted,true,DWRITE_TEXT_ALIGNMENT_TRAILING);
        text(734,112,L"SNOOZE",style::label,t.muted,true,DWRITE_TEXT_ALIGNMENT_CENTER);
        for(int i : m.order)if(m.visible(i))row(i);
        box(671,94,1,tableBottom(m)-95,edge);
        const int y=footerTop(m);
        auto summary=m.applying()?std::wstring(L"Update in progress"):m.count(true)?
            std::to_wstring(m.count(true))+L" selected  \u00b7  "+amount(m.size()):count?L"Choose what to install":
            m.checking?L"Looking for updates":L"No updates selected";
        text(25,y+3,summary,17,t.text,true);
        text(25,y+29,!saved?L"Could not save update preferences.":m.applying()?
            L"Keep Gadget open until this finishes.":m.optionalCount()?
            L"Update All skips unchecked new runtimes.":m.paired()?L"Plugin and Stern install together.":asleep?
            L"Snooze hides alerts only. Clear Install to skip.":m.partial?
            L"Check your connection and try again.":L"Only available updates can be selected.",14,t.muted);
        text(26,y+57,L"Check again",14,hover==Refresh?t.text:accent,true);
        if (kiki::product::edition.publicUpdates) {
            text(140,y+57,L"More options",14,hover==Options?t.text:accent,true);
            text(260,y+57,L"Download build",14,hover==Preview?t.text:accent,true);
        }
        button(y,Close,387,86,L"Close");
        button(y,Apply,485,159,L"Update selected");
        button(y,ApplyAll,656,152,L"Update All");
    }
    void indicator(ULONGLONG tick) {
        const auto pulse=launchpad::dashboard::guidedSetupAuraOpacity(tick,0);
        for(int r=16;r>=10;--r){
            const auto tone=mix(mix(colors.top,bg,9),green,int((17-r)*pulse*5));
            ellipse(37-r,67-r,2*r,2*r,tone);
        }
        ellipse(27,57,20,20,mix(bg,green,int(44+60*pulse)));
        line(37,61,37,69,well,1.9f);
        line(33,65,37,69,well,1.9f);line(41,65,37,69,well,1.9f);
        line(32,72,42,72,well,1.9f);
    }
};
}
