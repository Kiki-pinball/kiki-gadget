#define UNICODE
#define _UNICODE
#define NOMINMAX
#include "platform/windows/dialogs/Notice.h"
#include "LedFadeTraceWindow.h"
#include "modules/workspace/shell/ToolWindowChrome.h"
#include "platform/windows/style/ControlSurface.h"
#include "platform/windows/style/SpecialtyColors.h"
#include "platform/windows/style/Style.h"
#include "LedFadeTrace.h"
#include <commdlg.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <memory>
#include <sstream>
#include <stdexcept>

namespace ui_style = kiki::native::ui_style;

namespace kiki::native::led_replay {
namespace {
enum { Open=7201, Cases, Previous, Next, Details, Help };
constexpr COLORREF FirmwareColor=ui_style::trace::firmware, ModelColor=ui_style::trace::model;
std::wstring wide(const std::string &s) {
    const int count=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),nullptr,0);
    std::wstring w(count,L' ');
    if (count) MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,s.data(),static_cast<int>(s.size()),w.data(),count);
    return w;
}
struct View {
    explicit View(HWND owner) : brushes(tool_chrome::rememberedTheme(owner)) {}
    tool_chrome::ThemeBrushes brushes;
    HWND hwnd=nullptr;
    HFONT font=nullptr,mono=nullptr;
    FadeTraceReport report;
    std::wstring file;
    std::size_t selected=0,point=0,selectedCommand=0;
    RECT plot{};
    ~View() { if (font) DeleteObject(font); if (mono) DeleteObject(mono); }
    int px(int value) const { return kiki::native::dpi_scaling::scaled(hwnd, value); }
    HWND control(int id) const { return GetDlgItem(hwnd,id); }
    void add(const wchar_t *type,const wchar_t *text,DWORD style,int id) {
        tool_chrome::addChild(hwnd, GetModuleHandleW(nullptr), type, text, style, id);
    }
    void fonts() {
        HFONT next=ui_style::createPixelFont(-px(ui_style::font::compactBodyPixels), FW_NORMAL, ui_style::font::bodyFace);
        HFONT fixed=ui_style::createPixelFont(-px(ui_style::font::detailPixels), FW_NORMAL, ui_style::font::fixedFace);
        for (int id : {Open,Cases,Previous,Next,Details,Help}) SendMessageW(control(id),WM_SETFONT,reinterpret_cast<WPARAM>(id==Details?fixed:next),TRUE);
        if (font) DeleteObject(font);
        if (mono) DeleteObject(mono);
        font=next;mono=fixed;
    }
    void layout() {
        RECT r;GetClientRect(hwnd,&r);
        const int margin = px(ui_style::surface_style::tool::margin);
        const int gap = px(ui_style::space::large);
        const int height = px(ui_style::surface_style::tool::actionHeight);
        const int nextX = r.right - margin - px(118);
        const int previous = nextX - gap - px(116);
        const int cases = margin + px(184) + gap;
        MoveWindow(control(Open),margin,margin,px(184),height,TRUE);
        MoveWindow(control(Cases),cases,margin,std::max(1,previous-gap-cases),px(280),TRUE);
        MoveWindow(control(Previous),previous,margin,px(116),height,TRUE);
        MoveWindow(control(Next),nextX,margin,px(118),height,TRUE);
        MoveWindow(control(Help),margin,margin+height+gap,r.right-2*margin,px(70),TRUE);
        plot={px(72),px(165),r.right-px(28),std::max(px(250),static_cast<int>(r.bottom)-px(255))};
        MoveWindow(control(Details),margin,plot.bottom+px(43),r.right-2*margin,std::max(px(100),static_cast<int>(r.bottom-plot.bottom)-px(43)-margin),TRUE);
        InvalidateRect(hwnd,nullptr,FALSE);
    }
    const FadeTrace *trace() const { return report.traces.empty()?nullptr:&report.traces[selected]; }
    std::size_t commandAt(std::uint64_t ns) const {
        const auto &commands=trace()->commands;
        auto it=std::upper_bound(commands.begin(),commands.end(),ns,[](auto time,const auto &c){return time<c.ns;});
        return it==commands.begin()?0:static_cast<std::size_t>(it-commands.begin()-1);
    }
    void update(bool followPoint=true) {
        const auto *t=trace();if (!t) return;
        point=std::min(point,t->points.size()-1);
        const auto &p=t->points[point];
        if (followPoint) selectedCommand=commandAt(p.ns);
        const auto &c=t->commands[selectedCommand];
        EnableWindow(control(Previous),selectedCommand>0);
        EnableWindow(control(Next),selectedCommand+1<t->commands.size());
        std::wostringstream info;
        info<<std::fixed<<std::setprecision(2)<<L"At "<<p.ns/1e9<<L" s: ";
        if (p.known) info<<L"Firmware "<<p.firmwarePercent()<<L"% | Kiki model "<<p.modelPercent()<<L"% | difference "<<std::abs(p.firmwarePercent()-p.modelPercent())<<L" percentage points";
        else info<<L"Starting state unknown. These values cannot establish a reliable comparison.";
        info<<L"\r\nInternal firmware level: "<<p.raw<<L" / 32768 (0x"<<std::hex<<std::uppercase<<std::setw(4)<<std::setfill(L'0')<<p.raw<<std::dec<<L"); Kiki level: "<<p.modeled<<L" / 255. Not measured light output.";
        info<<L"\r\nSelected command at "<<c.ns/1e9<<L" s";
        if (c.line) info<<L", capture line "<<c.line;else info<<L" (synthetic test command)";
        info<<L", node "<<t->slot<<L", lamp "<<t->index<<L". ";
        if (c.invalidates) info<<L"This command is outside the fade probe's scope; state becomes unknown.";
        else info<<L"Set level "<<c.target<<L" / 255; fade count "<<c.count<<L" (Kiki models "<<c.count*16<<L" ms).";
        info<<L"\r\nCommand byte: 0x"<<std::hex<<std::setw(2)<<c.opcode<<L". Payload bytes (hex; offsets at left; transport header/checksum not present):";
        for (std::size_t i=0;i<c.payload.size();++i) {
            if (i%16==0) info<<L"\r\n"<<std::setw(3)<<i<<L": ";
            info<<std::setw(2)<<c.payload[i]<<L' ';
        }
        info<<L"\r\nPayload bits (each group is one byte, in the same order):\r\n";
        for (auto b:c.payload) {for(int bit=7;bit>=0;--bit) info<<((b>>bit)&1);info<<L' ';}
        info<<L"\r\nSource: "<<wide(t->source)<<L"\r\nProfile: "<<wide(report.profile)<<L" | Firmware SHA-256: "<<wide(report.firmwareHash);
        SetWindowTextW(control(Details),info.str().c_str());
        std::wostringstream help;
        help<<wide(t->description)<<L"\r\nSolid teal = firmware. Dashed purple = Kiki replay. Gaps = unknown state. Vertical markers = commands; click the graph or use Previous / Next.";
        if (t->outsideRange) help<<L" Internal firmware values exceed the normal range here; inspect the raw values below.";
        SetWindowTextW(control(Help),help.str().c_str());
        InvalidateRect(hwnd,nullptr,FALSE);
    }
    bool load(const std::wstring &path) {
        try {
            const auto size=std::filesystem::file_size(path);
            if (size>4*1024*1024) throw std::runtime_error("Trace report exceeds 4 MB; export a shorter interval.");
            std::ifstream in(std::filesystem::path(path),std::ios::binary);
            std::string bytes(static_cast<std::size_t>(size),'\0');
            if (!in.read(bytes.data(),static_cast<std::streamsize>(bytes.size()))) throw std::runtime_error("Cannot read trace report.");
            FadeTraceReport next;std::string error;
            if (!parseFadeTrace(bytes,&next,&error)) throw std::runtime_error(error);
            report=std::move(next);file=path;selected=point=0;
            SendMessageW(control(Cases),CB_RESETCONTENT,0,0);
            for (const auto &t:report.traces) {
                const auto label=wide(t.name)+L" - node "+std::to_wstring(t.slot)+L", lamp "+std::to_wstring(t.index);
                SendMessageW(control(Cases),CB_ADDSTRING,0,reinterpret_cast<LPARAM>(label.c_str()));
            }
            SendMessageW(control(Cases),CB_SETCURSEL,0,0);
            EnableWindow(control(Cases),TRUE);update();return true;
        } catch (const std::exception &e) {kiki::native::notice::show(hwnd,wide(e.what()).c_str(),L"Cannot open fade comparison",MB_OK|MB_ICONERROR);return false;}
    }
    void choose() {
        std::array<wchar_t,32768> path{};OPENFILENAMEW d{};d.lStructSize=sizeof(d);d.hwndOwner=hwnd;
        d.lpstrFile=path.data();d.nMaxFile=static_cast<DWORD>(path.size());
        d.lpstrFilter=L"Firmware fade traces (*.json)\0*.json\0All files\0*.*\0\0";
        d.lpstrTitle=L"Open a firmware fade trace to compare lamp brightness";
        std::wstring folder=file.empty()?L"":std::filesystem::path(file).parent_path().wstring();
        d.lpstrInitialDir=folder.empty()?nullptr:folder.c_str();d.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_NOCHANGEDIR;
        if (GetOpenFileNameW(&d)) load(path.data());
    }
    void next(bool forward) {
        const auto *t=trace();if(!t)return;
        auto c=selectedCommand;
        if(forward) {if(c+1>=t->commands.size())return;++c;} else {if(!c)return;--c;}
        selectedCommand=c;
        const auto at=t->commands[c].ns;
        auto p=std::lower_bound(t->points.begin(),t->points.end(),at,[](const auto &v,auto ns){return v.ns<ns;});
        point=std::min(static_cast<std::size_t>(p-t->points.begin()),t->points.size()-1);update(false);
    }
    void click(int x,int y) {
        const auto *t=trace();if(!t||x<plot.left||x>plot.right||y<plot.top||y>plot.bottom)return;
        const auto ns=t->points.front().ns+static_cast<std::uint64_t>((x-plot.left)*double(t->points.back().ns-t->points.front().ns)/(plot.right-plot.left));
        auto p=std::lower_bound(t->points.begin(),t->points.end(),ns,[](const auto &v,auto at){return v.ns<at;});
        point=std::min(static_cast<std::size_t>(p-t->points.begin()),t->points.size()-1);update();
    }
    void paint(HDC dc, const RECT &r) {
        const auto &theme = brushes.theme();
        FillRect(dc, &r, brushes.background());
        RECT panel = plot;
        InflateRect(&panel, px(8), px(8));
        ui_style::toolPanel(hwnd, dc, panel, theme, theme.well);
        SelectObject(dc,font);
        SetBkMode(dc,TRANSPARENT);
        SetTextColor(dc,theme.text);
        const auto *t=trace();if(!t)return;
        double ceiling=100;for(const auto &p:t->points) if(p.known) ceiling=std::max(ceiling,std::ceil(p.firmwarePercent()/25)*25);
        auto x=[&](std::uint64_t at){return plot.left+static_cast<int>((at-t->points.front().ns)*double(plot.right-plot.left)/(t->points.back().ns-t->points.front().ns));};
        auto y=[&](double value){return plot.bottom-static_cast<int>(value*(plot.bottom-plot.top)/ceiling);};
        auto line=[&](int x1,int y1,int x2,int y2){MoveToEx(dc,x1,y1,nullptr);LineTo(dc,x2,y2);};
        HPEN grid=CreatePen(PS_SOLID,1,theme.edge);auto old=SelectObject(dc,grid);
        for(int i=0;i<=4;++i) {
            const auto label=std::to_wstring(static_cast<int>(ceiling*i/4))+L"%";
            int row=y(ceiling*i/4);line(plot.left,row,plot.right,row);TextOutW(dc,px(18),row-px(9),label.c_str(),static_cast<int>(label.size()));
            auto at=t->points.front().ns+(t->points.back().ns-t->points.front().ns)*i/4;
            std::wostringstream seconds;seconds<<std::fixed<<std::setprecision(2)<<at/1e9<<L" s";
            auto labelTime=seconds.str();TextOutW(dc,x(at)-px(25),plot.bottom+px(9),labelTime.c_str(),static_cast<int>(labelTime.size()));
        }
        int previous=-100;
        for(const auto &c:t->commands) if(c.ns>=t->points.front().ns&&c.ns<=t->points.back().ns&&x(c.ns)>previous+2) {previous=x(c.ns);line(previous,plot.top,previous,plot.bottom);}
        SelectObject(dc,old);DeleteObject(grid);
        for(bool firmware:{false,true}) {
            LOGBRUSH brush{BS_SOLID,firmware?FirmwareColor:ModelColor,0};
            HPEN pen=ExtCreatePen(PS_GEOMETRIC|PS_ENDCAP_FLAT|(firmware?PS_SOLID:PS_DASH),px(2),&brush,0,nullptr);old=SelectObject(dc,pen);bool started=false;
            for(const auto &p:t->points) {if(!p.known){started=false;continue;}int xx=x(p.ns),yy=y(firmware?p.firmwarePercent():p.modelPercent());if(started)LineTo(dc,xx,yy);else MoveToEx(dc,xx,yy,nullptr);started=true;}
            SelectObject(dc,old);DeleteObject(pen);
        }
        HPEN cursor=CreatePen(PS_DOT,1,theme.text);old=SelectObject(dc,cursor);line(x(t->points[point].ns),plot.top,x(t->points[point].ns),plot.bottom);SelectObject(dc,old);DeleteObject(cursor);
        std::wostringstream summary;summary<<std::fixed<<std::setprecision(2)<<L"Internal brightness comparison   |   Largest known difference: "<<t->maximumDifference<<L" percentage points";
        auto label=summary.str();TextOutW(dc,plot.left,plot.top-px(27),label.c_str(),static_cast<int>(label.size()));
    }
};
LRESULT CALLBACK procedure(HWND hwnd,UINT msg,WPARAM wp,LPARAM lp) {
    auto *v=reinterpret_cast<View*>(GetWindowLongPtrW(hwnd,GWLP_USERDATA));
    if(!v)return DefWindowProcW(hwnd,msg,wp,lp);
    switch(msg) {
    case WM_SIZE:v->layout();return 0;
    case WM_GETMINMAXINFO:reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize={v->px(860),v->px(640)};return 0;
    case WM_DPICHANGED:{auto *r=reinterpret_cast<RECT*>(lp);SetWindowPos(hwnd,nullptr,r->left,r->top,r->right-r->left,r->bottom-r->top,SWP_NOZORDER|SWP_NOACTIVATE);v->fonts();v->layout();return 0;}
    case WM_COMMAND:
        if(LOWORD(wp)==Open)v->choose();
        if(LOWORD(wp)==Previous)v->next(false);
        if(LOWORD(wp)==Next)v->next(true);
        if(LOWORD(wp)==Cases&&HIWORD(wp)==CBN_SELCHANGE){auto n=SendMessageW(v->control(Cases),CB_GETCURSEL,0,0);if(n>=0&&static_cast<std::size_t>(n)<v->report.traces.size()){v->selected=n;v->point=0;v->update();}}
        return 0;
    case WM_LBUTTONDOWN:v->click(static_cast<short>(LOWORD(lp)),static_cast<short>(HIWORD(lp)));return 0;
    case WM_DRAWITEM:
        tool_chrome::drawStandardButton(reinterpret_cast<const DRAWITEMSTRUCT *>(lp),
                                        v->brushes.theme(), {0, 0, 0, Open});
        return TRUE;
    case WM_CTLCOLORSTATIC: case WM_CTLCOLOREDIT: case WM_CTLCOLORLISTBOX:
        return tool_chrome::colorChild(msg, wp, lp, v->brushes.theme(),
                                       v->brushes.background(), v->brushes.panel());
    case WM_PAINT:
        tool_chrome::paintBuffered(hwnd, [v](HDC dc, const RECT &bounds) {
            const int saved = SaveDC(dc);
            v->paint(dc, bounds);
            RestoreDC(dc, saved);
        });
        return 0;
    case WM_ERASEBKGND:return 1;
    case WM_CLOSE:DestroyWindow(hwnd);return 0;
    case WM_NCDESTROY:SetWindowLongPtrW(hwnd,GWLP_USERDATA,0);delete v;break;
    }
    return DefWindowProcW(hwnd,msg,wp,lp);
}
}
HWND showFadeTrace(HWND owner,const std::wstring &suggestedFile) {
    WNDCLASSW wc{};wc.lpfnWndProc=procedure;wc.hInstance=GetModuleHandleW(nullptr);wc.lpszClassName=L"KikiFadeTraceWindow";wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    if(!RegisterClassW(&wc)&&GetLastError()!=ERROR_CLASS_ALREADY_EXISTS)return nullptr;
    auto v=std::make_unique<View>(owner);
    HWND hwnd=CreateWindowExW(WS_EX_CONTROLPARENT,wc.lpszClassName,L"Lamp fade comparison - firmware and Kiki",WS_OVERLAPPEDWINDOW|WS_CLIPCHILDREN,CW_USEDEFAULT,CW_USEDEFAULT,1100,800,owner,nullptr,wc.hInstance,nullptr);
    if(!hwnd)return nullptr;
    v->hwnd=hwnd;SetWindowLongPtrW(hwnd,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(v.get()));
    tool_chrome::applyFrame(hwnd, v->brushes.theme());
    v->add(L"BUTTON",L"Open firmware trace...",WS_TABSTOP|BS_PUSHBUTTON,Open);
    v->add(L"COMBOBOX",L"Lamp or test case",WS_TABSTOP|CBS_DROPDOWNLIST|WS_VSCROLL,Cases);
    v->add(L"BUTTON",L"Previous",WS_TABSTOP|BS_PUSHBUTTON,Previous);
    v->add(L"BUTTON",L"Next",WS_TABSTOP|BS_PUSHBUTTON,Next);
    v->add(L"STATIC",L"Open a firmware fade trace to compare a lamp with Kiki. The report includes raw protocol bytes and controlled tests.\r\nReports are generated by Kiki's trace_led.py tool from your own Deadpool firmware; Gadget does not need Python to view them.",SS_LEFT,Help);
    v->add(L"EDIT",L"Choose a report, then click a point on the graph. Raw command bytes and decoded values will appear here.",WS_TABSTOP|WS_VSCROLL|WS_HSCROLL|ES_MULTILINE|ES_READONLY|ES_AUTOVSCROLL,Details);
    SendMessageW(v->control(Details),EM_SETLIMITTEXT,65536,0);
    for (int id:{Cases,Previous,Next}) EnableWindow(v->control(id),FALSE);
    v->fonts();v->layout();ShowWindow(hwnd,SW_SHOW);UpdateWindow(hwnd);
    View *state=v.release();
    if(!suggestedFile.empty()) {state->file=suggestedFile;std::error_code ec;if(std::filesystem::is_regular_file(suggestedFile,ec))state->load(suggestedFile);}
    return hwnd;
}
}
