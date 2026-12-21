#pragma once
#include "platform/windows/dialogs/ChoiceDialog.h"
#include <FL/Fl_Double_Window.H>

class Fl_Hold_Browser;
class Fl_Check_Button;

namespace kiki::lite::ui {
class ChoiceWindow final : public Fl_Double_Window {
public:
    using Items = std::vector<native::choice::Item>;
    ChoiceWindow(const std::string &heading, const std::string &instruction,
                 const std::string &detail, const Items &items, int current,
                 const char *confirm, bool remember = false);
    int ask(HWND owner);
    bool remembered() const;
    int result() const { return result_; }

private:
    Fl_Hold_Browser *list_ = nullptr;
    Fl_Check_Button *remember_ = nullptr;
    std::vector<int> ids_;
    int result_ = native::choice::kDismissed;
};

} // namespace kiki::lite::ui
