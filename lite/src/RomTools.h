#pragma once
#ifdef _WIN32
#include "modules/runtime/host/RuntimeHost.h"
#else
#include "DesktopSession.h"
#include "modules/launchpad/controls/QuickSwitch.h"
#endif
#include <memory>

namespace kiki::lite::ui {
#ifdef _WIN32
bool liteAssets(const std::string &path, std::string *data, std::string *mime);
#else
std::string desktopToolDocument(unsigned index,const std::string &profile,bool fps);
#endif
class RomTools {
public:
#ifdef _WIN32
    RomTools(native::RuntimeHost &runtime, const native::PortablePaths &paths,
             const native::LaunchSettings &launch, const std::wstring &folder);
#else
    explicit RomTools(DesktopSession &runtime);
    const std::vector<native::quick_switch::Candidate> &switches() const;
#endif
    ~RomTools();
    void show(unsigned index);
    void refresh();
    bool fps = false;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace kiki::lite::ui
