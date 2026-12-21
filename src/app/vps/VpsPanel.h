#pragma once
#ifndef UNICODE
#define UNICODE
#define _UNICODE
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "../DiscoveryDialog.h"
#include "modules/launchpad/vps_feedback/VpsFeedback.h"
#include "platform/windows/style/Surface2D.h"
#include "platform/windows/style/FeaturedAction.h"
#include <map>

namespace kiki::gadget_app::vps_ui {
namespace chrome = native::tool_chrome;
namespace ui = native::ui_style;
namespace style = ui::surface_style;
namespace feedback = native::vps_feedback;
using ui::Surface2D;
using feedback::Release;
using feedback::Action;
using feedback::Mode;

enum class Icon { None, Download, Heart, Star, Comment, Bell, Moon, Check, Search, Filter,
                  Down, Open, Close, Sort, Pencil, Expand, Back, Copy };
enum class Look { Normal, Primary, Outline, Picker, Link, Plain, Tool, Check, Picture, Snooze };

struct Bounds { int x, y, w, h; };
struct Button {
    Bounds box;
    std::wstring label;
    Look look;
    Icon icon, suffix;
};

void symbol(Surface2D &s, Icon icon, float cx, float cy, COLORREF ink, COLORREF background);
bool openSite(HWND owner, const std::wstring &url);
bool copyDraft(HWND owner, const std::wstring &body);
std::wstring joined(const std::vector<std::wstring> &names, const wchar_t *delimiter = L"  ·  ");

// Native controls own focus, selection, input and accessibility. They borrow
// the same buffered Direct2D artwork as their parent, as in Check for Updates.
struct Panel : discovery::Dialog {
    std::wstring palette;
    std::filesystem::path config;
    const int width, height;
    int cx = 0, cy = 0, hover = 0, initial = Close;
    ui::DcRenderer renderer;
    style::Colors colors{};
    native::tool_theme::ButtonColors featured{};
    std::map<int, Button> buttons;
    HDC surface = nullptr;
    HBITMAP bitmap = nullptr;
    HGDIOBJ original = nullptr;
    HFONT inputFont = nullptr;
    int inputPixels = 0;
    bool dirty = true, ready = false;
    bool painting = false, pendingLayout = false, pendingPaint = false;
    // WIC and COM can dispatch another paint while decoding a preview.
    // Both the list rows and the panel use the same Direct2D target.
    struct PaintPass {
        Panel &panel;
        const bool started;
        explicit PaintPass(Panel &view);
        ~PaintPass();
    };
    Panel(std::filesystem::path directory, std::wstring scheme, int w, int h);
    ~Panel() override;
    void open(HWND owner);
    void create() final;
    void layout() final;
    void paint(HDC dc, const RECT &client) final;
    HWND initialFocus() const final { return control(initial); }
    void button(int id, const std::wstring &label, Bounds box, Look look = Look::Normal,
                Icon icon = Icon::None, Icon suffix = Icon::None, bool enabled = true);
    void drawButton(Surface2D &s, int id, const Button &b);
    void showControl(int id, Bounds bounds);
    void scaleInput(int id);
    void addList(int id, const wchar_t *name);
    void placeList(int id, Bounds bounds, int rowHeight);
    void fillList(int id, const std::vector<std::wstring> &items, int index);
    int selection(int id) const;
    bool drawItem(const DRAWITEMSTRUCT &item) final;
    virtual void row(Surface2D &, const DRAWITEMSTRUCT &, float, float, float) {}
    virtual void rowPhoto(const DRAWITEMSTRUCT &) {}
    void focus(int id);
    void redraw();
    bool render();
    void releaseBuffer();
    RECT pixels(Bounds bounds) const;
    float sx() const { return static_cast<float>(cx) / width; }
    float sy() const { return static_cast<float>(cy) / height; }
    virtual void setup() = 0;
    virtual void arrange() = 0;
    virtual void draw(Surface2D &) = 0;
    virtual void photos(HDC) {}
    static LRESULT CALLBACK face(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
};

struct Option {
    std::wstring title, detail, note, badge;
};
int choose(HWND owner, const std::wstring &palette, const std::wstring &title,
           const std::wstring &subtitle, const std::vector<Option> &options,
           int current, bool readOnly = false);
void credits(HWND owner, const std::wstring &palette, const Release &release);
} // namespace kiki::gadget_app::vps_ui
