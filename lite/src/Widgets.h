#pragma once

#include <FL/Fl_Button.H>
#include <FL/Fl_Double_Window.H>
#include <FL/Fl_Group.H>
#include <FL/Fl_Input.H>
#include <FL/Fl_Widget.H>

#include <functional>
#include <string>

namespace kiki::lite::ui {
// The default Gadget palette. Keep the native shell independent of a web view.
inline const auto paper = fl_rgb_color(37, 20, 47);
inline const auto top = fl_rgb_color(48, 28, 62);
inline const auto well = fl_rgb_color(25, 14, 33);
inline const auto edge = fl_rgb_color(81, 54, 94);
inline const auto tile = fl_rgb_color(64, 39, 78);
inline const auto selected = fl_rgb_color(85, 50, 99);
inline const auto ink = fl_rgb_color(250, 246, 255);
inline const auto muted = fl_rgb_color(198, 183, 209);
inline const auto accent = fl_rgb_color(208, 161, 255);
inline const auto lime = fl_rgb_color(161, 237, 116);
inline const auto onLime = fl_rgb_color(23, 32, 16);
inline const auto amber = fl_rgb_color(255, 212, 142);
inline const auto note = fl_rgb_color(47, 28, 58);

inline constexpr int width = 792, height = 520;
inline constexpr int left = 22, content = width - 2 * left, right = width - left;
inline constexpr int body = 151, footer = height - 58, half = (content - 10) / 2;
using Click = std::function<void()>;

enum class Symbol {
    Blank, Download, Folder, Card, Archive, Check, Host, Plus, Key, Install,
    Error, Info, Guide, Back, Next, Retry, Search, Shield, File,
    LeftBat, RightBat, ActionKey, Coin, Play, Switches, Playfield, Performance, Devices
};
enum class Style { Service, Cabinet, Tool, DisplayToggle, Logo, Plain, Primary, Stop, Quiet, Tab, ActiveTab, Route, Choice, Chosen };

void theme();
void showWindow(Fl_Window &window);
enum class Tab { Setup, Add, Games, IC };
Fl_Window *aboutWindow();
void dialogHeader(int w, const std::string &heading, const std::string &detail);
class PromptWindow final : public Fl_Double_Window {
    bool accepted_ = false;
    Fl_Button *initial_ = nullptr;
public:
    PromptWindow(std::string message, const std::string &action, bool destructive = false);
    bool ask(Fl_Window *parent);
    bool accepted() const { return accepted_; }
};
bool confirmPrompt(const std::string &message, const std::string &action, bool destructive = false);
void showAlert(const std::string &message);
void frame(Tab tab, Click setup, Click add, Click games, Click guide, Click insider = {});
void panel(int x, int y, int w, int h, Fl_Color color = well, Fl_Color border = edge);
void rule(int x, int y, int w);
Fl_Widget *text(int x, int y, int w, int h, const std::string &label, int size = 14,
                Fl_Color color = ink, bool bold = false, bool wrap = false);
void title(const std::string &heading, const std::string &subtitle);
void symbol(int x, int y, Symbol kind, Fl_Color color = accent);
void notice(int y, const std::string &detail, Symbol kind = Symbol::Info, Fl_Color color = accent);
void item(int x, int y, int w, Symbol icon, const std::string &label, const std::string &detail,
          Fl_Color color = accent);
Fl_Input *input(int x, int y, int w, const std::string &value, bool search = false);
Fl_Button *button(int x, int y, int w, const std::string &label, Click clicked,
                  Style style = Style::Plain, Symbol icon = Symbol::Blank);
Fl_Button *card(int x, int y, int w, Symbol icon, const std::string &label,
                const std::string &detail, Click clicked, Style style = Style::Route);
void bar(int y, const unsigned &percent);
} // namespace kiki::lite::ui
