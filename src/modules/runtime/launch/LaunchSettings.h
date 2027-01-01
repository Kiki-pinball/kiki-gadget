#pragma once
#include <string>

namespace kiki::native {
struct LaunchSettings {
    std::wstring gamePath;
    std::wstring sysrootPath;
    std::wstring statePath;
    std::wstring profileId;
    std::wstring runtimePath;
    std::wstring openH264Path;
    std::wstring runtimeOptions;
    // Derived per launch from the selected table/shared media; never global.
    std::wstring nodeLcdBankPath;
    bool videoDecode = true;
    bool debugLogs = false;
    // Copied from this game's preferences for this launch; never global.
    bool showStartupMessages = true;
    bool spike2RomSet = false;
};

} // namespace kiki::native
