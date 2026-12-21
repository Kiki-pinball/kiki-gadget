#include "TableFileAcceptance.h"

#include <filesystem>
#include <wchar.h>

namespace kiki::gadget_app {

bool vpxTableFileInsideGameFolder(const std::wstring &path,
                                  const std::wstring &gameDirectory) {
    if (path.empty() || gameDirectory.empty()) return false;
    const std::filesystem::path chosen =
        std::filesystem::path(path).lexically_normal();
    if (_wcsicmp(chosen.extension().c_str(), L".vpx") != 0) return false;
    std::wstring root =
        std::filesystem::path(gameDirectory).lexically_normal().wstring();
    while (!root.empty() && (root.back() == L'\\' || root.back() == L'/'))
        root.pop_back();
    if (root.empty()) return false;
    root += std::filesystem::path::preferred_separator;
    const std::wstring file = chosen.wstring();
    return file.size() > root.size() &&
           _wcsnicmp(file.c_str(), root.c_str(), root.size()) == 0;
}

}  // namespace kiki::gadget_app
