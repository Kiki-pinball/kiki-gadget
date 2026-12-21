#include "Symbols.h"
#include <FL/fl_draw.H>

namespace kiki::lite::ui {
void glyph(int x, int y, Symbol kind, Fl_Color color) {
    fl_color(color);
    fl_line_style(FL_SOLID | FL_CAP_ROUND | FL_JOIN_ROUND, 2);
    const auto line = [=](int a, int b, int c, int d) { fl_line(x+a, y+b, x+c, y+d); };
    const auto join = [=](int a, int b, int c, int d, int e, int f) {
        fl_line(x+a, y+b, x+c, y+d, x+e, y+f);
    };
    switch (kind) {
    case Symbol::Download:
        line(10,2,10,12); join(6,8,10,12,14,8);
        join(3,13,3,17,17,17); line(17,17,17,13); break;
    case Symbol::Folder:
        join(2,16,2,4,8,4); join(8,4,10,6,18,6);
        join(18,6,18,16,2,16); line(3,9,17,9); break;
    case Symbol::Card:
        join(4,18,4,2,12,2); join(12,2,16,6,16,18); line(16,18,4,18);
        for (int i = 7; i <= 11; i += 2) line(i,5,i,8);
        line(9,14,12,14); break;
    case Symbol::Archive:
        fl_rect(x+2,y+3,16,5); fl_rect(x+4,y+8,12,9); line(8,11,12,11); break;
    case Symbol::Check:
        join(3,10,8,15,17,5); break;
    case Symbol::Host:
        fl_rounded_rect(x+2,y+3,17,12,2); line(10,15,10,18); line(6,18,14,18); break;
    case Symbol::Plus:
        line(4,10,16,10); line(10,4,10,16); break;
    case Symbol::Key:
        fl_arc(x+2,y+2,10,10,0,360); line(10,10,17,17); line(14,14,17,11); break;
    case Symbol::Install:
        join(2,6,10,2,18,6); join(18,6,10,10,2,6); join(2,6,2,14,10,18);
        join(10,18,18,14,18,6); line(10,10,10,18); break;
    case Symbol::Info:
    case Symbol::Error:
        fl_arc(x+2,y+2,17,17,0,360);
        if (kind == Symbol::Info) { line(10,9,10,14); fl_pie(x+9,y+5,3,3,0,360); }
        else { line(10,6,10,11); fl_pie(x+9,y+13,3,3,0,360); }
        break;
    case Symbol::Guide:
        join(10,5,6,3,2,3); join(2,3,2,15,6,15); join(6,15,10,17,14,15);
        join(14,15,18,15,18,3); join(18,3,14,3,10,5); line(10,5,10,17); break;
    case Symbol::Back:
        join(12,5,7,10,12,15); break;
    case Symbol::Next:
        join(8,5,13,10,8,15); break;
    case Symbol::Retry:
        fl_arc(x+3,y+3,15,15,215,500); join(3,3,3,8,8,8); break;
    case Symbol::Search:
        fl_arc(x+2,y+2,13,13,0,360); line(13,13,18,18); break;
    case Symbol::Shield:
        join(3,5,10,2,17,5); join(17,5,16,13,10,18);
        join(10,18,4,13,3,5); join(7,10,9,12,13,8); break;
    case Symbol::File:
        join(4,18,4,2,12,2); join(12,2,16,6,16,18); line(16,18,4,18);
        join(12,2,12,7,16,7); line(7,10,13,10); line(7,14,12,14); break;
    case Symbol::LeftBat:
    case Symbol::RightBat: {
        const auto mirror = [=](int a) { return x+(kind == Symbol::LeftBat ? a : 20-a); };
        fl_polygon(mirror(6),y+4,mirror(17),y+12,mirror(15),y+16,mirror(3),y+12);
        fl_pie(mirror(5)-4,y+4,9,9,0,360);
        fl_pie(mirror(16)-2,y+12,5,5,0,360);
        break;
    }
    case Symbol::ActionKey:
        fl_arc(x+3,y+3,15,15,0,360); fl_pie(x+7,y+7,7,7,0,360); break;
    case Symbol::Coin:
        fl_arc(x+2,y+2,17,17,0,360); line(10,7,10,13); break;
    case Symbol::Play:
        fl_polygon(x+5,y+3,x+17,y+10,x+5,y+17); break;
    case Symbol::Switches:
        fl_rounded_rect(x+1,y+5,19,11,5); fl_pie(x+11,y+8,5,5,0,360); break;
    case Symbol::Playfield:
        join(2,7,10,3,18,7); join(18,7,10,11,2,7);
        join(2,12,10,16,18,12); break;
    case Symbol::Performance:
        join(1,11,5,11,8,3); join(8,3,12,17,15,9); line(15,9,19,9); break;
    case Symbol::Devices:
        fl_rounded_rect(x+4,y+4,13,13,2);
        for (int i : {8,12}) {
            line(i,1,i,4); line(i,16,i,19); line(1,i,4,i); line(16,i,19,i);
        }
        fl_rectf(x+8,y+8,5,5); break;
    case Symbol::Blank: break;
    }
    fl_line_style(0);
}

void drawTile(int x, int y, Symbol kind, Fl_Color color) {
    fl_color(fl_color_average(color, well, color == accent ? 0.20f : 0.14f));
    fl_rounded_rectf(x,y,36,36,9);
    glyph(x+8,y+8,kind,color);
}
} // namespace kiki::lite::ui
