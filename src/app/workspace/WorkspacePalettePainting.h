#pragma once

#include "WorkspacePaletteRouting.h"
#include "platform/windows/style/ControlSurface.h"

namespace kiki::native::workspace::toolkit {

inline void icon(ui_style::Surface2D &s, int id, float x, float y, COLORREF ink, bool active) {
    const auto line = [&](float a, float b, float c, float d) {
        s.line(x+a, y+b, x+c, y+d, ink);
    };
    const auto frame = [&](float a, float b, float w, float h) {
        line(a+1,b,a+w-1,b); line(a,b+1,a,b+h-1);
        line(a+1,b+h,a+w-1,b+h); line(a+w,b+1,a+w,b+h-1);
    };
    const auto dot = [&](float a, float b, float r) {
        s.ellipse(x+a-r, y+b-r, 2*r, 2*r, ink);
    };
    switch (id) {
    case IdWindowPin:
        line(-4,-7,4,-7); line(-3,-7,-3,0); line(3,-7,3,0);
        line(-3,0,-6,3); line(3,0,6,3); line(-6,3,6,3); line(0,3,0,8);
        break;
    case IdPaletteCollapse:
        for (int offset : {-3, 3}) {
            const int delta = active ? 2 : -2;
            line(offset-delta,-5,offset+delta,0);
            line(offset+delta,0,offset-delta,5);
        }
        break;
    case IdWindowClose:
        line(-5,-5,5,5); line(5,-5,-5,5);
        break;
    case IdPaletteRomControls:
        frame(-10,-6,20,12);
        line(-7,0,-1,0); line(-4,-3,-4,3); dot(3,1,1.5f); dot(7,-2,1.5f);
        break;
    case IdPaletteSwitches:
        frame(-9,-9,18,18);
        for (int i : {-3,3}) { line(i,-9,i,9); line(-9,i,9,i); }
        s.box(x-3,y-3,6,6,ink);
        break;
    case IdPaletteLayoutEditor:
        line(-7,9,-7,-9); line(-7,-9,7,-9); line(7,-9,7,9);
        line(-7,3,-2,7); line(7,3,2,7); dot(-2,-4,2); dot(3,0,1.5f);
        break;
    case IdPaletteDevices:
        frame(-7,-7,14,14);
        s.box(x-3,y-3,6,6,ink,1);
        for (int i : {-3,3}) {
            line(i,-10,i,-7); line(i,7,i,10); line(-10,i,-7,i); line(7,i,10,i);
        }
        break;
    case IdPaletteCharts:
        line(-9,-9,-9,8); line(-9,8,9,8); line(-5,3,-1,-2);
        line(-1,-2,3,0); line(3,0,9,-8); line(4,-8,9,-8); line(9,-8,9,-3);
        break;
    case IdPalettePerformance:
        frame(-10,-8,20,14); line(-3,9,3,9); line(0,6,0,9);
        line(-7,0,-4,0); line(-4,0,-2,-5); line(-2,-5,1,3);
        line(1,3,3,-2); line(3,-2,5,0); line(5,0,7,0);
        break;
    case IdPalettePlaytests:
        frame(-8,-7,16,17); frame(-4,-10,8,5);
        line(-2,-1,3,2); line(3,2,-2,5); line(-2,5,-2,-1);
        break;
    case IdPaletteGuestSystem:
        frame(-10,-8,20,16); line(-6,-3,-3,0); line(-3,0,-6,3); line(0,3,5,3);
        break;
    case IdPaletteInsiderConnected:
        s.ellipse(x-7,y-8,7,7,ink,1.6f);
        line(-10,8,-9,5); line(-9,5,-6,3); line(-6,3,-1,3); line(-1,3,2,5); line(2,5,3,8);
        line(4,-6,6,-4); line(6,-4,4,-2); line(7,-9,10,-4); line(10,-4,7,1);
        break;
    case IdPaletteLogs:
        frame(-8,-10,16,20);
        for (int i : {-4,0,4}) line(-4,i,i==4 ? 1 : 4,i);
        break;
    case IdPaletteTopper:
        frame(-9,-8,18,10); line(-4,2,-4,6); line(4,2,4,6); line(-8,7,8,7); line(-4,-3,4,-3);
        break;
    case IdPaletteExpression:
        s.ellipse(x-7,y-10,14,14,ink,1.6f);
        line(-3,6,3,6); line(-2,9,2,9); line(-2,-4,0,-2); line(0,-2,2,-4); line(0,-2,0,4);
        break;
    case IdPaletteSecondScreen:
        line(-10,3,-10,-8); line(-10,-8,5,-8); line(5,-8,5,-5); line(-10,3,-5,3);
        frame(-2,-2,12,10);
        break;
    case IdPaletteChooseGame:
        for (int i : {-8,2}) for (int j : {-8,2}) frame(i,j,6,6);
        break;
    case IdPaletteAutoOpen:
        frame(-9,-5,14,13); line(-2,2,8,-8); line(2,-8,8,-8); line(8,-8,8,-2);
        if (!active) line(-9,-9,9,9);
        break;
    case IdPaletteStop:
        s.box(x-6,y-6,12,12,ink,2);
        break;
    case IdPalettePause:
        if (!active) {
            for (int i : {-5,1}) s.box(x+i,y-7,4,14,ink,1);
            break;
        }
        [[fallthrough]];
    case IdPaletteLaunchVpx:
        line(-4,-6,6,0); line(6,0,-4,6); line(-4,6,-4,-6);
        break;
    }
}

inline bool draw(const DRAWITEMSTRUCT &item, const tool_theme::Theme &theme, bool autoOpen,
                 bool mini, bool pinned) {
    using namespace ui_style;
    const int id = static_cast<int>(item.CtlID);
    POINT cursor{};
    const bool hot = item.CtlType == ODT_BUTTON && GetCursorPos(&cursor) &&
                     WindowFromPoint(cursor) == item.hwndItem;
    const bool disabled = (item.itemState & ODS_DISABLED) != 0;
    const bool pressed = (item.itemState & ODS_SELECTED) != 0;
    const auto c = surface_style::colors(theme);
    wchar_t buffer[512]{};
    GetWindowTextW(item.hwndItem, buffer, 512);
    const std::wstring_view label(buffer);
    const UINT dpi = GetDpiForWindow(item.hwndItem);
    const bool drawn = drawControl(item.hDC, item.rcItem, dpi, theme.background,
        [&](Surface2D &s, float width, float height) {
            const float x = width/2, y = height/2;
            constexpr auto center = DWRITE_TEXT_ALIGNMENT_CENTER;
            constexpr auto left = DWRITE_TEXT_ALIGNMENT_LEADING;
            if (id == IdPaletteGame) {
                s.text(0, y, label, 16, c.text, true, left, width, 13);
                return;
            }
            if (id == IdPaletteClock) {
                s.text(width, y, label, 13, c.muted, false, DWRITE_TEXT_ALIGNMENT_TRAILING, width, 11);
                return;
            }
            if (id == IdPaletteGameStatus) {
                const bool stopped = label == L"Stopped";
                const bool paused = label == L"Paused";
                const float cy = mini ? y : 8;
                s.ellipse(0, cy-4, 8, 8, stopped || paused ? c.snooze : c.green);
                const auto status = mini && label == L"VPX attached" ? L"VPX" :
                                    label == L"ROM running" ? L"Running" : label;
                s.text(14, cy, status, mini ? 13 : 15, c.text, true, left, width-14, 11);
                if (!mini) s.text(0, 28, stopped ? L"Tools still use this game." :
                    paused ? L"Resume to play." : L"Tools connected.", 12, c.muted, false, left, width, 11);
                return;
            }
            const bool launch = id == IdPaletteLaunchVpx && label == kiki::gadget_app::ui_text::runInVpx;
            const bool active = (id == IdPaletteAutoOpen && autoOpen) ||
                (id == IdWindowPin && pinned) || (id == IdPaletteFps && label == L"FPS On");
            const bool media = id == IdPalettePause || id == IdPaletteStop || id == IdPaletteLaunchVpx;
            const bool utility = id == IdWindowPin || id == IdWindowClose || id == IdPaletteCollapse ||
                id == IdPaletteAutoOpen || id == IdPaletteChooseGame || id == IdPaletteFps;
            const bool controlsShown = id == IdPaletteRomControls && label == L"Hide Controls";
            const auto normal = controlsShown ? c.group : utility ? (active ? c.group : theme.background) :
                                launch ? c.green : media ? c.button : c.selected;
            const auto ink = disabled ? c.muted : launch ? color::background :
                utility && !hot ? (active ? c.accent : c.muted) : c.text;
            const auto fill = disabled ? c.well : pressed ? surface_style::actionFill(normal, ink, true) :
                hot ? tool_theme::blendColor(normal, launch ? c.text : c.accent, 18, 100) : normal;
            if (media || utility) {
                s.box(.5f, .5f, width-1, height-1, fill, 5, media && !launch ? theme.edge : fill);
                if (id == IdPaletteFps) {
                    s.ellipse(8,y-3.5f,7,7,ink);
                    s.text(x+6,y,label,13,ink,false,center,width-20,11);
                } else if (id == IdPaletteLaunchVpx && !mini) {
                    if (launch) icon(s,id,18,y,ink,false);
                    s.text(x+(launch ? 9 : 0),y,label,14,ink,true,center,width-(launch ? 31 : 8),11);
                } else if (id == IdPaletteLaunchVpx && !launch) {
                    for (int dx : {-5,0,5}) s.ellipse(x+dx-1.5f,y-1.5f,3,3,ink);
                } else {
                    icon(s,id,x,y,id == IdPaletteStop ? c.red : ink,
                         id == IdPaletteCollapse ? mini : id == IdPalettePause ? label == L"Resume ROM" : active);
                }
                return;
            }
            s.box(0,0,width,height,fill);
            const bool tight = height < 46;
            icon(s,id,x,mini ? y : y-(tight ? 8 : 11),disabled || hot ? ink : c.accent,false);
            if (!mini) {
                const auto name = id == IdPalettePerformance ? L"Performance" :
                                  id == IdPaletteLogs ? L"Logs" : label;
                s.text(x,y+(tight ? 10 : 12),name,tight ? 13 : 15,ink,false,center,width-6,12);
            }
        });
    if (drawn && item.CtlType == ODT_BUTTON && owner_draw_button::focusVisible(item)) {
        RECT focus = item.rcItem;
        const int inset = MulDiv(button::focusInset, dpi, 96);
        InflateRect(&focus, -inset, -inset);
        DrawFocusRect(item.hDC, &focus);
    }
    return drawn;
}

}  // namespace kiki::native::workspace::toolkit
