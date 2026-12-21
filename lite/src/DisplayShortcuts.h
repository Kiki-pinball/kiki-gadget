#pragma once
#include "Preferences.h"
#include "platform/windows/InputMonitor.h"

namespace kiki::lite::ui {
class DisplayShortcuts {
public:
    static constexpr int first = 4;
    using Rows = std::array<native::bindings::Assignment,native::bindings::kActionCount-first>;
    Rows rows{};
    DisplayShortcuts();
    ~DisplayShortcuts();
    bool load(const fs::path &file);
    bool save(const fs::path &file);
    void attach(HWND hwnd, std::function<bool()> allowed);
    bool capture(bool controller,std::wstring &value);
    bool configure(native::display_action::Action &action);
    int match(native::bindings::Input input) const;
    void run(int row);
    bool enabled() const { return readable_; }
private:
    native::bindings::InputMonitor monitor_;
    HWND window_ = nullptr;
    std::function<bool()> allowed_;
    bool busy_ = false;
    bool readable_ = true;
    std::string original_;
    void consume(native::bindings::Input input);
    void sync();
    static LRESULT CALLBACK proc(HWND,UINT,WPARAM,LPARAM,UINT_PTR,DWORD_PTR);
};
} // namespace kiki::lite::ui
