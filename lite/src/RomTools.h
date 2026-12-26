#pragma once
#include "DesktopSession.h"
#include "modules/launchpad/controls/QuickSwitch.h"
#include <memory>

namespace kiki::lite::ui {
std::string desktopToolDocument(unsigned index,const std::string &profile,bool fps);
class RomTools {
public:
    explicit RomTools(DesktopSession &runtime);
    const std::vector<native::quick_switch::Candidate> &switches() const;
    ~RomTools();
    void show(unsigned index);
    void refresh();
    bool fps = false;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace kiki::lite::ui
