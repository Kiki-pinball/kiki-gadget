#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "NoticePainting.h"
#include "OptionalNotice.h"
#include "OwnedDialog.h"
#include "modules/workspace/shell/ToolWindowChrome.h"
#include "platform/windows/style/Surface2D.h"
#include <commctrl.h>
#include <array>
#include <algorithm>

namespace kiki::native::notice {
namespace {
namespace chrome=tool_chrome;
namespace style=ui_style::surface_style;
constexpr int Body=401, Cross=402, Remember=403;
constexpr auto ClassName=L"KikiNotice";
struct Button { int id; const wchar_t *label; };
struct Prompt {
    HWND window=nullptr;
    const SetupNotice *setup=nullptr;
    const wchar_t *checkbox=nullptr;
    const wchar_t *accept=L"OK";
    OptionalChoice choice=OptionalChoice::Cancelled;
    std::wstring title,message;
    std::array<Button,3> buttons{};
    int count=0,primary=0,cancel=0,result=0,hover=0;
    int width=560,height=214;
    UINT icon=0;
    tool_theme::Theme theme=tool_theme::kDefaultTheme;
    style::Colors colors=style::colors(theme);
    ui_style::DcRenderer renderer;
    HBRUSH well=nullptr;
    HFONT introFont=nullptr;
    ~Prompt(){
        if(introFont)DeleteObject(introFont);
        if(well)DeleteObject(well);
    }
    void applyIntroFont() {
        if(!checkbox)return;
        const auto next=ui_style::createPointFont(dpi_scaling::forWindow(window),ui_style::font::bodyPoints);
        if(!next)return;
        SendMessageW(child(Body),WM_SETFONT,reinterpret_cast<WPARAM>(next),FALSE);
        if(introFont)DeleteObject(introFont);
        introFont=next;
    }
    bool configure(UINT flags) {
        if(flags & ~(MB_TYPEMASK|MB_ICONMASK|MB_DEFMASK))return false;
        icon=flags&MB_ICONMASK;
        auto add=[&](int id,const wchar_t *label){buttons[count++]={id,label};};
        switch(flags&MB_TYPEMASK) {
        case MB_OK:add(IDOK,accept);cancel=IDOK;break;
        case MB_OKCANCEL:add(IDOK,L"OK");cancel=IDCANCEL;break;
        case MB_RETRYCANCEL:add(IDRETRY,L"&Retry");cancel=IDCANCEL;break;
        case MB_YESNO:case MB_YESNOCANCEL:
            add(IDYES,L"&Yes");add(IDNO,L"&No");
            if((flags&MB_TYPEMASK)==MB_YESNOCANCEL)cancel=IDCANCEL;
            break;
        default:return false;
        }
        if(cancel==IDCANCEL)add(IDCANCEL,L"Cancel");
        if(setup) {
            if(buttons[0].id==IDOK) buttons[0].label=setup->action;
            else if(buttons[0].id==IDYES && count==2) {
                buttons[0].label=setup->action;
                buttons[1].label=L"&Cancel";
            }
        }
        const auto index=int((flags&MB_DEFMASK)>>8);
        primary=buttons[index<count?index:0].id;
        return true;
    }
    HWND child(int id) const {return GetDlgItem(window,id);}
    void copy() const {
        std::wstring value=title+L"\r\n\r\n"+message+L"\r\n\r\n";
        for(int i=0;i<count;++i)value+=std::wstring(buttons[i].label+(buttons[i].label[0]==L'&'))+L"    ";
        const auto bytes=(value.size()+1)*sizeof(wchar_t);
        HGLOBAL block=GlobalAlloc(GMEM_MOVEABLE,bytes);
        if(!block)return;
        if(auto *p=GlobalLock(block)){
            memcpy(p,value.c_str(),bytes);GlobalUnlock(block);
            if(OpenClipboard(window)){
                if(EmptyClipboard() && SetClipboardData(CF_UNICODETEXT,block))block=nullptr;
                CloseClipboard();
            }
        }
        if(block)GlobalFree(block);
    }
    static LRESULT CALLBACK input(HWND w,UINT msg,WPARAM wp,LPARAM lp,UINT_PTR,DWORD_PTR data){
        auto &d=*reinterpret_cast<Prompt*>(data);
        const auto id=GetDlgCtrlID(w);
        if(msg==WM_KEYDOWN && wp=='C' && GetKeyState(VK_CONTROL)<0) {
            DWORD a=0,b=0;
            if(id==Body)SendMessageW(w,EM_GETSEL,reinterpret_cast<WPARAM>(&a),reinterpret_cast<LPARAM>(&b));
            if(a==b){d.copy();return 0;}
        }
        if(msg==WM_MOUSEMOVE && id!=Body && d.hover!=id){
            TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,w,0};TrackMouseEvent(&track);
            d.hover=id;InvalidateRect(w,nullptr,FALSE);
        }
        if(msg==WM_MOUSELEAVE && d.hover==id){d.hover=0;InvalidateRect(w,nullptr,FALSE);}
        return DefSubclassProc(w,msg,wp,lp);
    }
    bool create(){
        chrome::applyFrame(window,theme);
        well=CreateSolidBrush(colors.well);
        const auto add=[&](int id,const wchar_t *label,DWORD flags){
            HWND control=chrome::addChild(window,GetModuleHandleW(nullptr),id==Body?L"EDIT":L"BUTTON",label,flags,id);
            return control && SetWindowSubclass(control,input,1,reinterpret_cast<DWORD_PTR>(this));
        };
        if(!well||!add(Body,message.c_str(),ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL|WS_TABSTOP))return false;
        if(checkbox) {
            applyIntroFont();
            if(!add(Remember,checkbox,WS_TABSTOP|BS_AUTOCHECKBOX))return false;
            auto footer=theme;
            footer.background=colors.bottom;
            chrome::applyCheckBoxTheme(child(Remember),footer);
        }
        for(int i=0;i<count;++i)if(!add(buttons[i].id,buttons[i].label,WS_TABSTOP))return false;
        return !cancel||add(Cross,L"Close",0);
    }
    void layout(){
        RECT b{};GetClientRect(window,&b);
        const auto px=[&](int n){return chrome::scaled(window,n);};
        owned_dialog::roundCorners(window,b.right,b.bottom,px(26),&colors.line);
        if(setup) {
            painting::layoutSetup(GetDpiForWindow(window),b,child(Cross),child(Body),
                child(buttons[0].id),count==2?child(buttons[1].id):nullptr);
            return;
        }
        if(cancel)MoveWindow(child(Cross),b.right-px(53),px(15),px(34),px(34),TRUE);
        MoveWindow(child(Body),px(38),px(82),b.right-px(76),b.bottom-px(184),TRUE);
        if(checkbox) MoveWindow(child(Remember),px(24),b.bottom-px(64),b.right-px(170),px(36),TRUE);
        const int step=std::min(px(113),int(b.right-px(38))/count);
        for(int i=0;i<count;++i)
            MoveWindow(child(buttons[i].id),b.right-px(24)+px(10)-(count-i)*step,
                       b.bottom-px(68),step-px(10),px(44),TRUE);
    }
    void paint(HDC dc) {
        const auto scale=GetDpiForWindow(window)/96.f;
        RECT r{};GetClientRect(window,&r);
        const float w=r.right/scale,h=r.bottom/scale;
        renderer.draw(dc,r,scale,scale,[&](auto &target, auto &write) {
            ui_style::Surface2D surface(target, write);
            painting::frame(surface, colors, w, h, title, icon, cancel != 0, setup, checkbox != nullptr);
        });
    }
    void button(const DRAWITEMSTRUCT &item) {
        if(setup && item.CtlID==Cross && ui_style::setup::captionButton(
            item,colors,ui_style::WindowGlyph::Close,hover==Cross))return;
        const auto scale=GetDpiForWindow(window)/96.f;
        renderer.draw(item.hDC,item.rcItem,scale,scale,[&](auto &target, auto &write) {
            ui_style::Surface2D surface(target, write);
            if (!setup) painting::backdrop(surface, target, item.hwndItem, scale, colors);
            const int id = static_cast<int>(item.CtlID);
            const wchar_t *label = nullptr;
            for(int i=0;i<count;++i)if(buttons[i].id==id)label=buttons[i].label;
            if (label || id == Cross)
                painting::button(surface, colors, item.rcItem.right/scale, label, id==primary,
                    hover==id || (item.itemState&ODS_SELECTED),
                    (item.itemState&ODS_FOCUS) && !(item.itemState&ODS_NOFOCUSRECT), setup != nullptr);
        });
    }
    static LRESULT CALLBACK procedure(HWND w,UINT msg,WPARAM wp,LPARAM lp) {
        auto *p=reinterpret_cast<Prompt*>(GetWindowLongPtrW(w,GWLP_USERDATA));
        if(msg==WM_NCCREATE){
            p=static_cast<Prompt*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            p->window=w;SetWindowLongPtrW(w,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(p));
        }
        if(!p)return DefWindowProcW(w,msg,wp,lp);
        LRESULT reply=0;
        if(msg==WM_NCHITTEST && (p->setup || p->checkbox))
            return chrome::hitTest(w,lp,&Cross,1,{false,p->setup ? ui_style::setup::headerHeight : 62});
        if(owned_dialog::handleFrame(w,msg,wp,lp,chrome::scaled(w,62),&reply))return reply;
        switch(msg) {
        case WM_CREATE:if(!p->create())return -1;p->layout();return 0;
        case WM_SIZE:if(wp!=SIZE_MINIMIZED&&p->child(Body))p->layout();return 0;
        case WM_DPICHANGED:{
            const auto &r=*reinterpret_cast<RECT*>(lp);
            chrome::refreshChildFonts(w);
            p->applyIntroFont();
            SetWindowPos(w,nullptr,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOZORDER);
            return 0;
        }
        case DM_GETDEFID:{
            const auto focus=GetFocus();
            for(int i=0;i<p->count;++i)if(focus==p->child(p->buttons[i].id))
                return MAKELRESULT(p->buttons[i].id,DC_HASDEFID);
            return MAKELRESULT(p->primary,DC_HASDEFID);
        }
        case WM_COMMAND:case WM_CLOSE:{
            if(p->checkbox && msg==WM_COMMAND && HIWORD(wp)!=BN_CLICKED)return 0;
            int id=msg==WM_CLOSE?IDCANCEL:LOWORD(wp);
            // Capture only explicit confirmation, before the OK-only close mapping.
            if(p->checkbox && id==IDOK)
                p->choice=SendMessageW(p->child(Remember),BM_GETCHECK,0,0)==BST_CHECKED
                    ? OptionalChoice::Checked : OptionalChoice::Unchecked;
            if(id==IDCANCEL||id==Cross)id=p->cancel;
            for(int i=0;i<p->count;++i)if(id==p->buttons[i].id){
                p->result=id;DestroyWindow(w);break;
            }
            return 0;
        }
        case WM_CTLCOLOREDIT:case WM_CTLCOLORSTATIC:{
            auto dc=reinterpret_cast<HDC>(wp);
            SetTextColor(dc,p->colors.text);SetBkColor(dc,p->colors.well);
            return reinterpret_cast<LRESULT>(p->well);
        }
        case WM_DRAWITEM:p->button(*reinterpret_cast<DRAWITEMSTRUCT*>(lp));return TRUE;
        case WM_ERASEBKGND:return 1;
        case WM_PRINTCLIENT:p->paint(reinterpret_cast<HDC>(wp));return 0;
        case WM_PAINT:{PAINTSTRUCT ps{};auto dc=BeginPaint(w,&ps);p->paint(dc);EndPaint(w,&ps);return 0;}
        case WM_NCDESTROY:SetWindowLongPtrW(w,GWLP_USERDATA,0);break;
        }
        return DefWindowProcW(w,msg,wp,lp);
    }
    HWND open(HWND owner){
        WNDCLASSEXW cls{};
        cls.cbSize=sizeof(cls);cls.hInstance=GetModuleHandleW(nullptr);
        cls.lpfnWndProc=procedure;cls.lpszClassName=ClassName;cls.hCursor=LoadCursorW(nullptr,IDC_ARROW);
        if(!RegisterClassExW(&cls)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return nullptr;
        theme=chrome::rememberedTheme(owner);
        colors=style::colors(theme);
        MONITORINFO m{sizeof(m),{},{},0};
        if(!GetMonitorInfoW(MonitorFromWindow(owner,MONITOR_DEFAULTTONEAREST),&m))return nullptr;
        const auto dpi=owner?GetDpiForWindow(owner):GetDpiForSystem();
        const int maxH=MulDiv(m.rcWork.bottom-m.rcWork.top-12,96,dpi);
        width=std::min(setup?640:message.size()>300?650:560,MulDiv(m.rcWork.right-m.rcWork.left-12,96,dpi));
        const int minimum=setup?256:220;
        if(maxH<minimum||width<(setup||checkbox?380:310))return nullptr;
        if(setup || checkbox)height=minimum;
        HWND w=chrome::createOwnedWindow(cls.hInstance,owner,ClassName,title.c_str(),width,height,this,chrome::OwnedWindowKind::Dialog);
        if(!w)return nullptr;
        const auto body=child(Body);
        HDC dc=GetDC(body);
        auto before=SelectObject(dc,reinterpret_cast<HFONT>(SendMessageW(body,WM_GETFONT,0,0)));
        TEXTMETRICW metrics{};GetTextMetricsW(dc,&metrics);
        SelectObject(dc,before);ReleaseDC(body,dc);
        const int lines=int(SendMessageW(body,EM_GETLINECOUNT,0,0));
        const int needed=MulDiv(std::max(1,lines)*metrics.tmHeight,96,GetDpiForWindow(w))+(setup?206:190)+2*ui_style::field::paddingY;
        const bool summary=setup && setup->mark==ui_style::setup::Mark::Complete;
        height=std::clamp(needed,minimum,summary?std::min(maxH,520):maxH);
        RECT r{};GetWindowRect(w,&r);
        const int h=chrome::scaled(w,height);
        const int y=std::clamp<int>((r.top+r.bottom-h)/2,m.rcWork.top,std::max(m.rcWork.top,m.rcWork.bottom-h));
        SetWindowPos(w,nullptr,r.left,y,r.right-r.left,h,SWP_NOZORDER|SWP_NOACTIVATE);
        return w;
    }
};

bool presentThemed(Prompt &prompt,HWND owner,const wchar_t *text,const wchar_t *title,UINT flags) {
    HIGHCONTRASTW contrast{sizeof(contrast),0,nullptr};
    if(!prompt.configure(flags) ||
       (owner && GetWindowThreadProcessId(owner,nullptr)!=GetCurrentThreadId()) ||
       (SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(contrast),&contrast,0)&&(contrast.dwFlags&HCF_HIGHCONTRASTON)) ||
       !prompt.renderer.ready())
        return false;
    prompt.title=title?title:L"Kiki Gadget";prompt.message=text?text:L"";
    const auto window=prompt.open(owner);
    if(!window)return false;
    if(!prompt.checkbox)MessageBeep(prompt.icon);
    owned_dialog::runLoop(owner,window,prompt.child(prompt.primary));
    if(IsWindow(window))DestroyWindow(window);
    return true;
}

int present(HWND owner,const wchar_t *text,const wchar_t *title,UINT flags,const SetupNotice *setup) {
    Prompt prompt;
    if ((flags&MB_TYPEMASK)==MB_OK || (flags&MB_TYPEMASK)==MB_YESNO) prompt.setup=setup;
    return presentThemed(prompt,owner,text,title,flags) ? prompt.result : MessageBoxW(owner,text,title,flags);
}
} // namespace

int show(HWND owner,const wchar_t *text,const wchar_t *title,UINT flags) {
    return present(owner,text,title,flags,nullptr);
}

OptionalChoice showOptional(HWND owner,const wchar_t *text,const wchar_t *title,
                            const wchar_t *checkbox,const wchar_t *action) {
    Prompt prompt;
    prompt.checkbox=checkbox;
    prompt.accept=action;
    if(presentThemed(prompt,owner,text,title,MB_OK|MB_ICONINFORMATION))return prompt.choice;

    // Retain the checkbox in high contrast and when the renderer is unavailable.
    TASKDIALOGCONFIG dialog{};
    dialog.cbSize=sizeof(dialog);
    dialog.hwndParent=owner;
    dialog.dwFlags=TDF_POSITION_RELATIVE_TO_WINDOW|TDF_ALLOW_DIALOG_CANCELLATION;
    dialog.pszWindowTitle=L"Kiki Gadget";
    dialog.pszMainInstruction=title;
    dialog.pszContent=text;
    dialog.pszVerificationText=checkbox;
    const TASKDIALOG_BUTTON button{IDOK,action};
    dialog.cButtons=1;
    dialog.pButtons=&button;
    BOOL checked=FALSE;
    int clicked=0;
    if(FAILED(TaskDialogIndirect(&dialog,&clicked,nullptr,&checked)) || clicked!=IDOK)
        return OptionalChoice::Cancelled;
    return checked ? OptionalChoice::Checked : OptionalChoice::Unchecked;
}

int showSetup(HWND owner,const wchar_t *text,const wchar_t *title,UINT flags,const SetupNotice &setup) {
    return present(owner,text,title,flags,&setup);
}
} // namespace kiki::native::notice
