#include "GadgetUpdateSource.h"
#include "../../../core/SignedUpdateContract.h"

namespace kiki::native::gadget_update_source {
std::wstring migrateRetiredDefaultWhilePreservingCustomSource(
    const std::wstring &savedSource,
    const std::wstring &embeddedDefaultSource) {
    if (savedSource.empty()) return embeddedDefaultSource;
    // Match only the two retired defaults. Other files on the same hosts
    // may be user-selected feeds and must keep their original URL.
    constexpr std::wstring_view prefix = L"https://drive.google.com/file/d/";
    const auto key = savedSource.rfind(prefix, 0) == 0
        ? savedSource.substr(prefix.size(), savedSource.find(L'/', prefix.size()) - prefix.size())
        : savedSource;
    if (key.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_./:-") != std::wstring::npos)
        return savedSource;
    std::string digest;
    if (update::sha256Bytes(std::string(key.begin(), key.end()), &digest) &&
        (digest == "1e58b43707f21427b848e668231151c3fec2ac954479e59f4a0503b5d2f71793" ||
         digest == "a916a143f6469bb648d2b18ca5877af0f7129086816f6752c86b57edb4161147"))
        return embeddedDefaultSource;
    return savedSource;
}

}  // namespace kiki::native::gadget_update_source
