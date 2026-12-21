#define NOMINMAX
#define UNICODE
#include "PopupMenu.h"
#include "style/Surface2D.h"
#include <commctrl.h>
#include <oleacc.h>
#include <algorithm>
#include <cmath>
#include <cwctype>
#include <deque>
#include <vector>
#include <string>

namespace kiki::native {
namespace surface = ui_style::surface_style;
namespace menu = surface::menu;

namespace {
using Icon = PopupMenu::Icon;

// Shared 16-DIP line art, positioned relative to the centre of the icon column.
void drawIcon(ui_style::Surface2D &s, Icon icon, float x, float y, COLORREF ink, COLORREF ground) {
    const auto line = [&](float a, float b, float c, float d) {
        s.line(x+a, y+b, x+c, y+d, ink, 1.5f);
    };
    const auto frame = [&](float a, float b, float w, float h) {
        s.box(x+a, y+b, w, h, ground, 2, ink);
    };
    switch (icon) {
    case Icon::Star: {
        constexpr POINT points[] = {{0,-8},{2,-3},{8,-2},{4,2},{5,8},{0,5},
                                    {-5,8},{-4,2},{-8,-2},{-2,-3},{0,-8}};
        for (int i = 1; i <= 10; ++i)
            line(points[i-1].x, points[i-1].y, points[i].x, points[i].y);
        break;
    }
    case Icon::Folder:
        frame(-8,-6,7,6); frame(-8,-3,16,10); break;
    case Icon::Table:
        frame(-6,-8,12,16); s.ellipse(x-2,y-5,4,4,ink);
        line(-4,3,-1,5); line(4,3,1,5); break;
    case Icon::Update:
        line(-7,-4,6,-4); line(3,-7,6,-4); line(3,-1,6,-4);
        line(7,4,-6,4); line(-3,1,-6,4); line(-3,7,-6,4); break;
    case Icon::Image:
        frame(-8,-7,16,14); s.ellipse(x-5,y-4,3,3,ink);
        line(-6,5,-2,1); line(-2,1,0,3); line(0,3,4,-1); line(4,-1,7,2); break;
    case Icon::Files:
        frame(-7,-4,11,12); frame(-3,-8,11,12);
        line(0,-4,5,-4); line(0,-1,3,-1); break;
    case Icon::Display:
        frame(-8,-7,16,11); line(0,4,0,7); line(-4,7,4,7); break;
    case Icon::Book:
        frame(-8,-6,8,13); frame(0,-6,8,13); line(0,-5,0,7); break;
    case Icon::Sliders:
        for (int d : {-1, 1}) {
            line(-7,4*d,7,4*d);
            s.ellipse(x-3*d-2.5f,y+4*d-2.5f,5,5,ground);
            s.ellipse(x-3*d-2.5f,y+4*d-2.5f,5,5,ink,1.5f);
        }
        break;
    case Icon::Bell:
        s.box(x-5,y-6,10,11,ground,5,ink);
        s.box(x-4.5f,y-1,9,6,ground);
        line(-5,-1,-6,4); line(5,-1,6,4); line(-7,4,7,4);
        line(0,-8,0,-6); line(-1,7,1,7); break;
    case Icon::Remove:
        frame(-5,-4,10,12); line(-7,-5,7,-5); line(-2,-8,2,-8);
        line(-2,-1,-2,5); line(2,-1,2,5); break;
    case Icon::Keys:
        frame(-8,-6,16,12);
        for (int i = -1; i <= 1; ++i) line(i*4-0.5f,-2,i*4+0.5f,-2);
        line(-4,2,4,2); break;
    case Icon::Package:
        frame(-6,-3,12,10); frame(-8,-7,16,4); line(-2,0,2,0); break;
    case Icon::Download:
        line(0,-8,0,3); line(-4,-1,0,3); line(4,-1,0,3); line(-7,7,7,7); break;
    case Icon::Pulse:
        line(-8,1,-5,1); line(-5,1,-2,-6); line(-2,-6,2,6);
        line(2,6,5,-1); line(5,-1,8,-1); break;
    case Icon::None: break;
    }
}

struct Row {
    MSAAMENUINFO accessible{}; // Windows reads this prefix from dwItemData.
    HMENU parent = nullptr;
    int position = 0;
    std::wstring label;
    wchar_t mnemonic = 0;
    bool divider = false;
    bool submenu = false;
    bool primary = false;
    Icon icon = Icon::None;
    COLORREF swatch = CLR_INVALID;
    int width = 0;
    int leading = menu::padding, trailing = menu::padding;

    void setLabel(std::wstring_view source) {
        for (size_t i = 0; i < source.size(); ++i) {
            if (source[i] == L'&' && i+1 < source.size()) {
                if (source[++i] != L'&') mnemonic = std::towupper(source[i]);
            }
            label += source[i];
        }
        if (label.size() >= 3 && label.compare(label.size()-3, 3, L"...") == 0)
            label.replace(label.size()-3, 3, L"\u2026");
        accessible = {static_cast<DWORD>(MSAA_MENU_SIG), static_cast<DWORD>(label.size()), label.data()};
    }
};

bool highContrast() {
    HIGHCONTRASTW info{sizeof(info),0,nullptr};
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST,sizeof(info),&info,0) &&
           (info.dwFlags & HCF_HIGHCONTRASTON);
}
}  // namespace

struct PopupMenu::Style {
    HWND owner;
    UINT dpi;
    surface::Colors colors;
    ui_style::DcRenderer renderer;
    std::deque<Row> rows;
    HMENU root = nullptr;
    HBRUSH background = nullptr;
    bool attached = false;

    Style(HWND window, const tool_theme::Theme &theme)
        : owner(window), dpi(dpi_scaling::forWindow(owner)), colors(surface::colors(theme)) {}

    ~Style() {
        if (attached) RemoveWindowSubclass(owner, procedure, id());
        if (root) DestroyMenu(root);
        if (background) DeleteObject(background);
    }

    UINT_PTR id() const { return reinterpret_cast<UINT_PTR>(this); }

    bool attach(HMENU source, IconFor icons, SwatchFor swatches) {
        if (!renderer.ready()) return false;
        background = CreateSolidBrush(colors.well);
        root = CreatePopupMenu();
        if (!background || !root || !populate(source, root, icons, swatches)) return false;
        attached = SetWindowSubclass(owner, procedure, id(), id()) != FALSE;
        return attached;
    }

    // Keep the original tree intact for native fallback if any preparation fails.
    bool populate(HMENU source, HMENU target, IconFor icons = nullptr, SwatchFor swatches = nullptr) {
        MENUINFO info{};
        info.cbSize = sizeof(info);
        info.fMask = MIM_BACKGROUND | MIM_STYLE;
        info.dwStyle = MNS_NOCHECK; // The owner-drawn rows reserve their own check column.
        info.hbrBack = background;
        if (!SetMenuInfo(target, &info)) return false;
        const int count = GetMenuItemCount(source);
        // Align siblings, but let each submenu reserve only the gutters it uses.
        std::vector<Row *> siblings;
        bool checks = false, arrows = false;
        for (int i = 0; i < count; ++i) {
            MENUITEMINFOW item{};
            item.cbSize = sizeof(item);
            item.fMask = MIIM_FTYPE | MIIM_STATE | MIIM_ID | MIIM_SUBMENU | MIIM_STRING;
            if (!GetMenuItemInfoW(source,i,TRUE,&item) ||
                (item.fType & (MFT_BITMAP | MFT_OWNERDRAW))) return false;
            std::wstring name(item.cch+1, L'\0');
            item.dwTypeData = name.data();
            ++item.cch;
            if (!GetMenuItemInfoW(source,i,TRUE,&item)) return false;
            auto &row = rows.emplace_back();
            row.parent = target;
            row.position = i;
            row.divider = (item.fType & MFT_SEPARATOR) != 0;
            row.primary = (item.fState & MFS_DEFAULT) != 0;
            row.submenu = item.hSubMenu != nullptr;
            row.setLabel(name.c_str());
            if (icons && !row.divider)
                row.icon = icons(row.submenu ? GetMenuItemID(item.hSubMenu, 0) : item.wID);
            if (swatches && !row.divider) row.swatch = swatches(item.wID);
            siblings.push_back(&row);
            checks |= (item.fState & MFS_CHECKED) != 0;
            arrows |= row.submenu;
            row.width = row.divider ? 0 : static_cast<int>(std::ceil(
                renderer.textWidth(row.label, surface::secondary, row.primary)));
            const auto child = item.hSubMenu;
            if (child && !(item.hSubMenu = CreatePopupMenu())) return false;
            item.fMask |= MIIM_DATA;
            item.dwItemData = reinterpret_cast<ULONG_PTR>(&row);
            item.fType = MFT_OWNERDRAW;
            if (row.divider) item.fState |= MFS_DISABLED;
            if (!InsertMenuItemW(target,i,TRUE,&item)) {
                if (item.hSubMenu) DestroyMenu(item.hSubMenu);
                return false;
            }
            if (child && !populate(child,item.hSubMenu)) return false;
        }
        for (auto *row : siblings) {
            if (checks || icons || swatches) row->leading += menu::gutter;
            if (arrows) row->trailing += menu::gutter;
            row->width = std::clamp(row->width + row->leading + row->trailing,
                                    menu::minWidth, menu::maxWidth);
        }
        return count >= 0;
    }

    const Row *find(ULONG_PTR data) const {
        for (const auto &row : rows)
            if (reinterpret_cast<ULONG_PTR>(&row) == data) return &row;
        return nullptr;
    }

    void paint(ui_style::Surface2D &canvas, const Row &row, UINT state, float w, float h) const {
        canvas.clear(colors.well);
        const float cy = h/2;
        if (row.divider) {
            canvas.line(menu::padding,cy,w-menu::padding,cy,colors.line,1);
            return;
        }
        const bool disabled = state & (ODS_DISABLED | ODS_GRAYED);
        const bool active = !disabled && (state & (ODS_SELECTED | ODS_HOTLIGHT));
        const auto muted = tool_theme::blendColor(colors.well, colors.muted, 74, 100);
        const bool destructive = row.icon == Icon::Remove;
        const auto ink = disabled ? muted : destructive ? colors.red : colors.text;
        const auto accent = destructive ? colors.red : colors.accent;
        const auto fill = active ? colors.group : colors.well;
        if (active) {
            canvas.box(menu::inset, 2, w-2*menu::inset, h-4, fill, menu::corner);
            canvas.box(menu::inset+3, cy-7, 3, 14, accent, 1.5f);
        }
        const float x = menu::padding + 8;
        if (state & ODS_CHECKED) {
            const auto mark = disabled ? muted : colors.accent;
            canvas.box(x-9, cy-9, 18, 18, mark, 5);
            canvas.line(x-4, cy, x-1, cy+3, colors.well, 2);
            canvas.line(x-1, cy+3, x+5, cy-4, colors.well, 2);
        } else if (row.swatch != CLR_INVALID) {
            canvas.ellipse(x-6, cy-6, 12, 12, row.swatch);
        } else if (row.icon != Icon::None) {
            drawIcon(canvas, row.icon, x, cy, disabled ? muted : accent, fill);
        }
        canvas.text(row.leading,cy,row.label,surface::secondary,ink,row.primary,
                    DWRITE_TEXT_ALIGNMENT_LEADING,w-row.leading-row.trailing);
        // USER32 overlays a dark arrow after WM_DRAWITEM. Keep contrast on
        // every palette without drawing a second arrow.
        if (row.submenu)
            canvas.ellipse(w-23, cy-9, 18, 18, disabled ? muted : active ? accent : colors.muted);
    }

    LRESULT mnemonic(HMENU parent, wchar_t key) const {
        int first = -1, next = -1, current = -1, count = 0;
        for (const auto &row : rows) {
            if (row.parent != parent || row.divider || row.label.empty()) continue;
            const auto state = GetMenuState(parent,row.position,MF_BYPOSITION);
            if (state & MF_HILITE) current = row.position;
            if (state & (MF_DISABLED | MF_GRAYED)) continue;
            const auto letter = row.mnemonic ? row.mnemonic : std::towupper(row.label.front());
            if (letter != std::towupper(key)) continue;
            if (count == 0) first = row.position;
            ++count;
            if (current >= 0 && row.position > current && next < 0) next = row.position;
        }
        if (!count) return MAKELRESULT(0,MNC_IGNORE);
        return MAKELRESULT(next < 0 ? first : next,count == 1 ? MNC_EXECUTE : MNC_SELECT);
    }

    static LRESULT CALLBACK procedure(HWND window, UINT msg, WPARAM wp, LPARAM lp,
                                      UINT_PTR, DWORD_PTR data) {
        auto &self = *reinterpret_cast<Style *>(data);
        if (msg == WM_MEASUREITEM && !wp && lp) {
            auto &item = *reinterpret_cast<MEASUREITEMSTRUCT *>(lp);
            if (item.CtlType == ODT_MENU) {
                if (auto row = self.find(item.itemData)) {
                    item.itemWidth = dpi_scaling::pixels(self.dpi,row->width);
                    item.itemHeight = dpi_scaling::pixels(self.dpi,row->divider ? menu::divider : menu::row);
                    return TRUE;
                }
            }
        } else if (msg == WM_DRAWITEM && !wp && lp) {
            const auto &item = *reinterpret_cast<DRAWITEMSTRUCT *>(lp);
            if (item.CtlType == ODT_MENU) {
                if (auto row = self.find(item.itemData)) {
                    const auto &r = item.rcItem;
                    const float scale = self.dpi/96.f;
                    const bool drawn = self.renderer.draw(item.hDC,r,scale,scale,[&](auto &target, auto &write) {
                        // Menu rows share a DC. Paint in row-local coordinates.
                        target.SetTransform(D2D1::Matrix3x2F::Scale(scale,scale));
                        ui_style::Surface2D canvas(target,write);
                        self.paint(canvas,*row,item.itemState,(r.right-r.left)/scale,(r.bottom-r.top)/scale);
                    });
                    if (!drawn) {
                        const auto saved = SaveDC(item.hDC);
                        const auto px = [&](int n) { return dpi_scaling::pixels(self.dpi, n); };
                        const bool disabled = item.itemState & (ODS_DISABLED | ODS_GRAYED);
                        const bool active = !disabled && (item.itemState & (ODS_SELECTED | ODS_HOTLIGHT));
                        const auto &c = self.colors;
                        SetDCBrushColor(item.hDC, active ? c.group : c.well);
                        const auto brush = static_cast<HBRUSH>(GetStockObject(DC_BRUSH));
                        FillRect(item.hDC, &r, brush);
                        if (row->divider) {
                            const LONG y = (r.top + r.bottom) / 2;
                            RECT rule{r.left + px(menu::padding), y, r.right - px(menu::padding), y + px(1)};
                            SetDCBrushColor(item.hDC, c.line);
                            FillRect(item.hDC, &rule, brush);
                        } else {
                            RECT label = r;
                            label.left += px(row->leading);
                            label.right -= px(row->trailing);
                            SetBkMode(item.hDC, TRANSPARENT);
                            SetTextColor(item.hDC, disabled ? c.muted : row->icon == Icon::Remove ? c.red : c.text);
                            DrawTextW(item.hDC, row->label.c_str(), -1, &label,
                                      DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
                            if (item.itemState & ODS_CHECKED) {
                                RECT mark{r.left + px(menu::padding), r.top, label.left - px(12), r.bottom};
                                DrawTextW(item.hDC, L"\u2713", 1, &mark, DT_CENTER | DT_SINGLELINE | DT_VCENTER);
                            }
                            if (row->submenu) {
                                const LONG y = (r.top + r.bottom) / 2;
                                RECT arrow{r.right - px(23), y - px(9), r.right - px(5), y + px(9)};
                                SetDCBrushColor(item.hDC, c.muted);
                                FillRect(item.hDC, &arrow, brush);
                            }
                        }
                        RestoreDC(item.hDC,saved);
                    }
                    return TRUE;
                }
            }
        } else if (msg == WM_MENUCHAR) {
            const auto parent = reinterpret_cast<HMENU>(lp);
            for (const auto &row : self.rows)
                if (row.parent == parent) return self.mnemonic(parent,LOWORD(wp));
        }
        return DefSubclassProc(window,msg,wp,lp);
    }
};

PopupMenu::PopupMenu(HWND owner, HMENU menu, const tool_theme::Theme &theme, IconFor icons, SwatchFor swatches)
    : owner_(owner), menu_(menu) {
    if (owner && menu && !highContrast()) {
        auto style = std::make_unique<Style>(owner,theme);
        if (style->attach(menu, icons, swatches)) style_ = std::move(style);
    }
}

PopupMenu::~PopupMenu() {
    style_.reset();
    if (menu_) DestroyMenu(menu_);
}

HMENU PopupMenu::handle() const {
    return style_ ? style_->root : menu_;
}

UINT PopupMenu::choose(POINT anchor, UINT flags) const {
    return menu_ ? TrackPopupMenuEx(handle(),flags | TPM_RETURNCMD,
                                    anchor.x,anchor.y,owner_,nullptr) : 0;
}

}  // namespace kiki::native
