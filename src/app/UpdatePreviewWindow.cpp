#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "UpdatePreviewWindow.h"
#include "UpdatePreviewPainting.h"
#include "platform/windows/dialogs/OwnedDialog.h"
#include "platform/windows/style/FeaturedAction.h"
#include <commctrl.h>
#include <filesystem>
#include "core/AsyncSnapshot.h"
#include <mutex>

namespace kiki::gadget_app::update_preview {
namespace {
constexpr auto ClassName=L"KikiUpdateChecklist";
std::wstring file(const std::wstring &dir) {
    return dir.empty()?L"":(std::filesystem::path(dir)/L"update-checklist.ini").wstring();
}
std::wstring readPreferences(const std::wstring &path) {
    wchar_t value[4096]{};
    if(!path.empty())GetPrivateProfileStringW(L"Updates",L"Offers",L"",value,4096,path.c_str());
    return value;
}
bool savePreferences(const std::wstring &path,const Model &model) {
    return path.empty() || WritePrivateProfileStringW(L"Updates",L"Offers",model.preferences().c_str(),path.c_str());
}
struct Dialog {
    HWND window=nullptr;
    chrome::ThemeBrushes brushes;
    std::wstring config,palette;
    Model model;
    int hover=0;
    Result result=Result::Close;
    Actions actions;
    std::mutex lock;
    native::update_progress::Activity pending;
    void report(native::update_progress::Activity value) {
        std::lock_guard<std::mutex> guard(lock);
        pending=std::move(value);
    }
    Progress notify() {
        return [this](native::update_progress::Activity value){report(std::move(value));};
    }
    AsyncSnapshot<Model> scan;
    AsyncSnapshot<bool> apply;
    bool downloading=false;
    bool saved=true;
    bool animate=false;
    native::ui_style::DcRenderer renderer;
    HDC surface=nullptr;
    HBITMAP bitmap=nullptr;
    HGDIOBJ original=nullptr;
    int width=0,height=0;
    ~Dialog(){release();}
    void release(){
        if(original)SelectObject(surface,original);
        if(bitmap)DeleteObject(bitmap);
        if(surface)DeleteDC(surface);
        surface=nullptr;bitmap=nullptr;original=nullptr;
    }
    HWND child(int id) const { return GetDlgItem(window,id); }
    bool render(const RECT &area, bool indicatorOnly) {
        const auto featured = theme::featuredActionButton(palette,false,false);
        return renderer.draw(surface, area, float(width)/Width, float(height)/logicalHeight(model),
            [&](auto &target, auto &write) {
                View view(target, write, brushes.theme(), model, hover, featured.fill);
                if (indicatorOnly) view.background(Width, logicalHeight(model), style::colors(brushes.theme()));
                else view.draw(saved);
                const auto tick=animate ? GetTickCount64() : 1200;
                if (model.checking || model.applying()) view.spinner(tick);
                else if (model.alert()) view.indicator(tick);
            });
    }
    void pulse(){
        const bool working=model.checking||model.applying();
        if(!surface||(!working&&!model.alert()))return;
        const int cy=working?39:67;
        RECT area{MulDiv(19,width,Width),MulDiv(cy-18,height,logicalHeight(model)),
                  MulDiv(55,width,Width),MulDiv(cy+18,height,logicalHeight(model))};
        if (render(area, true)) InvalidateRect(window,&area,FALSE);
    }
    void redraw(){
        if(!surface)return;
        if (!render({0,0,width,height}, false)) {
            result = Result::Options;
            PostMessageW(window, WM_CLOSE, 0, 0);
            return;
        }
        if (model.canToggle(Gadget, false)) {
            const auto icon = static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr),
                MAKEINTRESOURCEW(101), IMAGE_ICON, 32, 32, LR_SHARED));
            const int y = top(Gadget,model) + rowHeight(Gadget)/2;
            if (icon) DrawIconEx(surface, MulDiv(84,width,Width), MulDiv(y-12,height,logicalHeight(model)),
                icon, MulDiv(24,width,Width), MulDiv(24,height,logicalHeight(model)), 0, nullptr, DI_NORMAL);
        }
        RedrawWindow(window,nullptr,nullptr,RDW_INVALIDATE|RDW_ALLCHILDREN);
    }
    // Native checkbox roles, tab order and keyboard behavior with a single
    // buffered illustration shared between the parent and the button faces.
    static LRESULT CALLBACK face(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data){
        auto &d=*reinterpret_cast<Dialog *>(data);
        const int id=GetDlgCtrlID(w);
        if(msg==WM_ERASEBKGND)return 1;
        if(msg==WM_PAINT||msg==WM_PRINTCLIENT){
            PAINTSTRUCT ps{};
            HDC dc=msg==WM_PAINT?BeginPaint(w,&ps):reinterpret_cast<HDC>(wp);
            RECT b{};GetClientRect(w,&b);
            POINT p{};MapWindowPoints(w,d.window,&p,1);
            if(d.surface)BitBlt(dc,0,0,b.right,b.bottom,d.surface,p.x,p.y,SRCCOPY);
            if(GetFocus()==w && !(SendMessageW(w,WM_QUERYUISTATE,0,0)&UISF_HIDEFOCUS)){
                InflateRect(&b,-2,-2);DrawFocusRect(dc,&b);
            }
            if(msg==WM_PAINT)EndPaint(w,&ps);
            return 0;
        }
        if(msg==WM_MOUSEMOVE&&d.hover!=id){
            TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,w,0};TrackMouseEvent(&track);
            d.hover=id;d.redraw();
        }
        if(msg==WM_MOUSELEAVE&&d.hover==id){d.hover=0;d.redraw();}
        if(msg==WM_SETFOCUS||msg==WM_KILLFOCUS)InvalidateRect(w,nullptr,FALSE);
        return DefSubclassProc(w,msg,wp,lp);
    }
    bool add(int id,const std::wstring &name,DWORD type=BS_PUSHBUTTON){
        HWND button=chrome::addChild(window,GetModuleHandleW(nullptr),L"BUTTON",name.c_str(),type|WS_TABSTOP,id);
        return button&&SetWindowSubclass(button,face,1,reinterpret_cast<DWORD_PTR>(this));
    }
    bool create(){
        extraRows=0;
        brushes.update(palette);
        chrome::applyFrame(window,brushes.theme());
        for(int i : model.order){
            if(i>=FirstShared) continue;
            const std::wstring name=model.items[i].name;
            const DWORD type=i==Group?BS_3STATE:BS_CHECKBOX;
            if(!add(Install+i,L"Install "+name,type))return false;
            if(i==Group&&!add(Fold,L"Collapse runtimes"))return false;
            if(!add(SleepItem+i,L"Snooze "+name+L" for three launches",type))return false;
        }
        return add(Refresh,L"Check again")&&(!kiki::product::edition.publicUpdates ||
            (add(Options,L"More options")&&add(Preview,L"Download latest Gadget build")))&&add(Close,L"Close")&&
            add(Apply,L"Update selected")&&add(ApplyAll,L"Update All")&&add(Cross,L"Close updates");
    }
    void place(int id,int x,int y,int w,int h){
        const int left=MulDiv(x,width,Width),up=MulDiv(y,height,logicalHeight(model));
        MoveWindow(child(id),left,up,MulDiv(x+w,width,Width)-left,MulDiv(y+h,height,logicalHeight(model))-up,FALSE);
    }
    int extraRows=0;
    bool syncRuntimeControls() {
        const int required=model.rows()-FirstShared;
        while(extraRows>required) {
            const int row=FirstShared+--extraRows;
            DestroyWindow(child(Install+row));
            DestroyWindow(child(SleepItem+row));
        }
        while(extraRows<required) {
            const int row=FirstShared+extraRows;
            if(!add(Install+row,L"",BS_CHECKBOX) || !add(SleepItem+row,L"",BS_CHECKBOX)) return false;
            ++extraRows;
        }
        // Grants can change display order without changing the number of controls.
        HWND previous=child(SleepItem+Stern);
        for(int row : model.order) {
            if(row<FirstShared)continue;
            for(int id : {Install+row,SleepItem+row}) {
                if(GetWindow(previous,GW_HWNDNEXT)!=child(id))
                    SetWindowPos(child(id),previous,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
                previous=child(id);
            }
        }
        return true;
    }
    void fitRows() {
        RECT bounds{}; GetWindowRect(window,&bounds);
        MONITORINFO monitor{sizeof(monitor),{},{},0};
        GetMonitorInfoW(MonitorFromWindow(window,MONITOR_DEFAULTTONEAREST),&monitor);
        const RECT work=monitor.rcWork;
        const int h=std::min<int>(chrome::scaled(window,logicalHeight(model)),work.bottom-work.top-12);
        const int y=std::clamp<LONG>(bounds.top,work.top,work.bottom-h);
        if(bounds.bottom-bounds.top!=h)
            SetWindowPos(window,nullptr,bounds.left,y,bounds.right-bounds.left,h,SWP_NOZORDER|SWP_NOACTIVATE);
        layout();
    }
    void layout(){
        if(!syncRuntimeControls()) { PostMessageW(window,WM_CLOSE,0,0); return; }
        const bool busy=apply.busy()||model.applying();
        BOOL motion=FALSE;
        const bool active=(model.checking||busy||model.alert())&&
            SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION,0,&motion,0)&&motion;
        if(active!=animate){
            if(active)SetTimer(window,1,66,nullptr);
            else KillTimer(window,1);
            animate=active;
        }
        for(int i : model.order){
            const bool visible=model.visible(i);
            const int x=runtime(i)?75:25,y=top(i,model),h=rowHeight(i);
            if(visible){
                place(Install+i,x,y,(i==Group?360:671)-x,h);
                place(SleepItem+i,672,y,135,h);
            }
            for(int id:{Install+i,SleepItem+i}){
                HWND w=child(id);
                const bool sleep=id>=SleepItem;
                if(sleep) chrome::setTextIfChanged(w,(std::wstring(L"Snooze ")+model.items[i].name+L" for three launches").c_str());
                SendMessageW(w,BM_SETCHECK,model.mark(i,sleep),0);
                EnableWindow(w,!busy&&model.canToggle(i,sleep));
                ShowWindow(w,visible?SW_SHOWNA:SW_HIDE);
            }
        }
        chrome::setTextIfChanged(child(Fold),model.expanded?L"Collapse runtimes":L"Expand runtimes");
        place(Fold,360,top(Group,model),311,rowHeight(Group));
        const int y=footerTop(model);
        place(Refresh,19,y+43,110,31);
        if (kiki::product::edition.publicUpdates) {
            place(Options,135,y+43,105,31);
            place(Preview,252,y+43,132,31);
            EnableWindow(child(Options),!busy);
            EnableWindow(child(Preview),!busy&&!model.checking&&bool(actions.preview));
        }
        place(Close,387,y,86,44);place(Apply,485,y,159,44);
        place(ApplyAll,656,y,152,44);place(Cross,772,12,38,38);
        for(int id:{Refresh,Fold,Close,Cross})EnableWindow(child(id),!busy);
        if(downloading)EnableWindow(child(Cross),TRUE);
        EnableWindow(child(Refresh),!busy&&!model.checking);
        EnableWindow(child(Apply),!busy&&model.count(true)>0);
        EnableWindow(child(ApplyAll),!busy&&model.canUpdateAll());
        redraw();
    }
    bool resize(){
        RECT bounds{};GetClientRect(window,&bounds);
        if(!bounds.right||!bounds.bottom)return true;
        width=bounds.right;height=bounds.bottom;
        release();
        HDC dc=GetDC(window);
        surface=CreateCompatibleDC(dc);
        bitmap=CreateCompatibleBitmap(dc,width,height);
        ReleaseDC(window,dc);
        if(!surface||!bitmap){release();return false;}
        original=SelectObject(surface,bitmap);
        native::owned_dialog::roundCorners(window,width,height,chrome::scaled(window,26),&brushes.theme().edge);
        layout();
        return true;
    }
    void refresh(){
        model=Model{};
        model.checking=true;
        hover=0;
        fitRows();
        report({});
        scan.request([this](const auto &cancel){return actions.check(cancel,notify());});
    }
    // The worker owns the catalog until take() hands it back to this thread.
    void poll(){
        if (scan.busy() || apply.busy()) {
            native::update_progress::Activity next;
            {
                std::lock_guard<std::mutex> guard(lock);
                std::swap(next,pending);
            }
            if (!next.empty()) { model.progress=std::move(next); redraw(); }
        }
        if(scan.busy()){
            try{
                auto found=scan.take();
                if(!found)return;
                model=std::move(*found);
                model.restore(readPreferences(config));
                if(!syncRuntimeControls()) { DestroyWindow(window); return; }
                for(int i : model.order){
                    const auto &item=model.items[i];
                    const auto label=std::wstring(L"Install ")+item.name+L" "+
                        (model.available(i)?model.installedLabel(i)+L" to "+item.offered:item.status);
                    chrome::setTextIfChanged(child(Install+i),label.c_str());
                }
            }catch(...){
                model=Model{};model.partial=true;
                for(auto &item:model.items)item.status=L"Check failed";
            }
            fitRows();
        }
        if(!apply.busy())return;
        try{
            auto finished=apply.take();
            if(!finished)return;
            result=*finished?Result::Applied:Result::Failed;
        }catch(...){result=Result::Failed;}
        if(downloading)result=Result::PreviewDownload;
        DestroyWindow(window);
    }
    void command(int id){
        if(downloading && (id==Cross||id==Close||id==IDCANCEL)){
            apply.cancel();
            DestroyWindow(window);
            return;
        }
        if(apply.busy()||model.applying())return;
        if (!kiki::product::edition.publicUpdates && (id==Options || id==Preview)) return;
        if(id==Close||id==Cross||id==IDCANCEL||id==Options){
            if(id==Options)result=Result::Options;
            scan.cancel();
            DestroyWindow(window);return;
        }
        if(model.checking)return;
        if(id==Refresh){refresh();return;}
        if(id==Preview && actions.preview){
            downloading=true;
            report({});
            model.progress={L"Finding the latest Gadget build",{}};
            apply.request([this](const auto &cancel){
                actions.preview(cancel,notify());
                return true;
            });
            layout();return;
        }
        if(id==ApplyAll||id==Apply){
            if(!model.count())return;
            auto previous=model;
            if(id==ApplyAll){model.selectAll();model.expanded=true;fitRows();UpdateWindow(window);}
            if(!model.count(true))return;
            if(!actions.confirm(window,model)){model=previous;fitRows();return;}
            const auto selection=model;
            report({});
            model.progress={L"Preparing updates",{}};
            apply.request([this,selection](const auto &cancel){
                return actions.apply(selection,cancel,notify());
            });
            layout();return;
        }
        if(id>=Install&&id<Install+model.rows())model.toggle(id-Install,false);
        else if(id>=SleepItem&&id<SleepItem+model.rows())model.toggle(id-SleepItem,true);
        else if(id==Fold)model.expanded=!model.expanded;
        else return;
        if(id!=Fold)saved=savePreferences(config,model);
        hover=0;
        if(id==Fold)fitRows();else layout();
    }
    static LRESULT CALLBACK procedure(HWND w,UINT msg,WPARAM wp,LPARAM lp){
        auto *d=reinterpret_cast<Dialog *>(GetWindowLongPtrW(w,GWLP_USERDATA));
        if(msg==WM_NCCREATE){
            d=static_cast<Dialog *>(reinterpret_cast<CREATESTRUCTW *>(lp)->lpCreateParams);
            d->window=w;
            SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(d));
        }
        if(!d)return DefWindowProcW(w,msg,wp,lp);
        LRESULT result=0;
        if(native::owned_dialog::handleFrame(w,msg,wp,lp,d->height*78/logicalHeight(d->model),&result))return result;
        switch(msg){
        case WM_CREATE: return d->renderer.ready()&&d->create()&&d->resize()?0:-1;
        case WM_SIZE: if(d->child(Cross)&&wp!=SIZE_MINIMIZED)d->resize();return 0;
        case WM_DPICHANGED:{
            const auto &area=*reinterpret_cast<const RECT *>(lp);
            MONITORINFO m{sizeof(m),{},{},0};
            GetMonitorInfoW(MonitorFromRect(&area,MONITOR_DEFAULTTONEAREST),&m);
            const int h=std::min<int>(area.bottom-area.top,m.rcWork.bottom-m.rcWork.top);
            const int width=std::min<int>(area.right-area.left,m.rcWork.right-m.rcWork.left);
            SetWindowPos(w,nullptr,std::clamp<LONG>(area.left,m.rcWork.left,m.rcWork.right-width),
                std::clamp<LONG>(area.top,m.rcWork.top,m.rcWork.bottom-h),width,h,SWP_NOZORDER);
            chrome::refreshChildFonts(w);return 0;
        }
        case DM_GETDEFID:{
            const auto focus=GetFocus();
            if(focus&&GetParent(focus)==w&&IsWindowEnabled(focus))
                return MAKELRESULT(GetDlgCtrlID(focus),DC_HASDEFID);
            return MAKELRESULT(Close,DC_HASDEFID);
        }
        case WM_COMMAND:
            if(HIWORD(wp)==BN_CLICKED)d->command(LOWORD(wp));
            return 0;
        case WM_TIMER:
            if(wp==1&&IsWindowVisible(w)&&!IsIconic(w))d->pulse();
            if(wp==2)d->poll();
            return 0;
        case WM_SETTINGCHANGE: if(d->child(Cross))d->layout();return 0;
        case WM_ERASEBKGND:return 1;
        case WM_PAINT:case WM_PRINTCLIENT:{
            PAINTSTRUCT ps{};
            HDC dc=msg==WM_PAINT?BeginPaint(w,&ps):reinterpret_cast<HDC>(wp);
            if(d->surface)BitBlt(dc,0,0,d->width,d->height,d->surface,0,0,SRCCOPY);
            if(msg==WM_PAINT)EndPaint(w,&ps);
            return 0;
        }
        case WM_CLOSE:d->command(Close);return 0;
        case WM_DESTROY:KillTimer(w,1);KillTimer(w,2);return 0;
        case WM_NCDESTROY:SetWindowLongPtrW(w,GWLP_USERDATA,0);break;
        }
        return DefWindowProcW(w,msg,wp,lp);
    }
    HWND open(HWND owner){
        WNDCLASSEXW cls{};
        cls.cbSize=sizeof(cls);cls.hInstance=GetModuleHandleW(nullptr);
        cls.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));cls.lpfnWndProc=procedure;cls.lpszClassName=ClassName;
        if(!RegisterClassExW(&cls)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return nullptr;
        MONITORINFO m{sizeof(m),{},{},0};
        GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&m);
        const auto dpi=owner?GetDpiForWindow(owner):GetDpiForSystem();
        const int width=std::min(Width,MulDiv(m.rcWork.right-m.rcWork.left-12,96,dpi));
        const int height=std::min(logicalHeight(model),MulDiv(m.rcWork.bottom-m.rcWork.top-12,96,dpi));
        return chrome::createOwnedWindow(cls.hInstance,owner,ClassName,L"Check for Updates",
            width,height,this,chrome::OwnedWindowKind::Dialog);
    }
};
} // namespace

void forgetSharedChoices(const std::wstring &configDirectory){
    const auto path=file(configDirectory);
    const auto value=readPreferences(path);
    if(value.empty())return;
    // Retain only public entries, including choices from the legacy layout.
    std::wstring kept;
    size_t start=0;
    for(int row : Model::publicSlots){
        const auto end=value.find(L';',start);
        if(end==value.npos)break;
        if(row>=0 && row!=Vpx) kept+=value.substr(start,end-start);
        kept+=L';';
        start=end+1;
    }
    if(kept!=value) WritePrivateProfileStringW(L"Updates",L"Offers",kept.c_str(),path.c_str());
}

void advanceReminders(const std::wstring &configDirectory){
    const auto path=file(configDirectory);
    auto value=readPreferences(path);
    bool changed=false;
    for(size_t i=2;i<value.size();++i){
        if(value[i]!=L';'||value[i-2]!=L':')continue;
        auto &digit=value[i-1];
        if(digit>=L'0'&&digit<=L'7'&&((digit-L'0')%4)){--digit;changed=true;}
    }
    if(changed)WritePrivateProfileStringW(L"Updates",L"Offers",value.c_str(),path.c_str());
}
void loadChoices(const std::wstring &configDirectory,Model &model){
    model.restore(readPreferences(file(configDirectory)));
}
Result show(HWND owner,const std::wstring &palette,const std::wstring &configDirectory,
            const Actions &actions,Model &selection){
    Result result=Result::Options;
    {
        Dialog dialog;
        dialog.palette=palette;dialog.config=file(configDirectory);dialog.actions=actions;
        if(HWND window=dialog.open(owner)){
            if(SetTimer(window,2,100,nullptr)){
                dialog.refresh();
                native::owned_dialog::runLoop(owner,window,dialog.child(Close));
                result=dialog.result;
                selection=dialog.model;
            }
            if(IsWindow(window))DestroyWindow(window);
        }
    }
    return result;
}
}
