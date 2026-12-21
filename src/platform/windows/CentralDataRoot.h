#pragma once

#include "../../core/ProductEdition.h"

#include <windows.h>
#include <shlobj.h>
#include <string>
#include <filesystem>

namespace kiki::native {

inline std::string trimDataReference(const std::string &text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    return text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

// Shared by the application and the update helper, independent of EXE location.
inline std::wstring centralDataRoot() {
    PWSTR folder = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &folder)))
        return {};
    std::wstring result(folder);
    CoTaskMemFree(folder);
    return result + kiki::product::edition.dataFolder;
}

inline bool isCentralDataReference(const std::filesystem::path &path,
                                   const std::filesystem::path &relative) {
    const auto root = centralDataRoot();
    const auto expected = relative.empty() ? std::filesystem::path(root)
                                          : std::filesystem::path(root) / relative;
    return !root.empty() && _wcsicmp(path.lexically_normal().c_str(),
        expected.lexically_normal().c_str()) == 0;
}

// Reconnect a previously Gadget-managed table to the chosen central store.
// Only reference files change; the old data is neither imported nor modified.
inline bool replacesPortableDataReference(const std::filesystem::path &previous,
                                          const std::filesystem::path &next,
                                          const std::filesystem::path &relative) {
    if (!previous.is_absolute() || !isCentralDataReference(next, relative)) return false;
    auto oldRoot = previous.lexically_normal();
    for (const auto &part : relative) { (void)part; oldRoot = oldRoot.parent_path(); }
    return _wcsicmp(oldRoot.filename().c_str(), L"KikiData") == 0 &&
        _wcsicmp((oldRoot / relative).lexically_normal().c_str(), previous.lexically_normal().c_str()) == 0;
}

}  // namespace kiki::native
