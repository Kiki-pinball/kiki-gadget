#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include "RelinkDetail.h"

namespace fs = std::filesystem;

namespace kiki::native::relink::detail {

void setError(std::wstring *out, const std::wstring &message) {
    if (out) *out = message;
}

std::wstring stripPrefix(std::wstring value) {
    for (;;) {
        if (value.rfind(L"\\\\?\\UNC\\", 0) == 0)
            value = L"\\\\" + value.substr(8);
        else if (value.rfind(L"\\??\\UNC\\", 0) == 0)
            value = L"\\\\" + value.substr(8);
        else if (value.rfind(L"\\\\?\\", 0) == 0)
            value.erase(0, 4);
        else if (value.rfind(L"\\??\\", 0) == 0)
            value.erase(0, 4);
        else break;
    }
    return value;
}

std::wstring absolute(const std::wstring &value) {
    if (value.empty()) return value;
    // UNC paths (\\server\share) are already absolute; don't try to make them absolute again
    if (value.size() >= 2 && value[0] == L'\\' && value[1] == L'\\') {
        return stripPrefix(fs::path(value).lexically_normal().wstring());
    }
    std::error_code failure;
    return stripPrefix(fs::absolute(value, failure).lexically_normal().wstring());
}

std::wstring physicalOldSpelling(const std::wstring &oldRoot) {
    const fs::path old(absolute(oldRoot));
    std::error_code failure;
    const fs::path parent = fs::weakly_canonical(old.parent_path(), failure);
    return failure ? old.wstring()
                   : stripPrefix((parent / old.filename()).wstring());
}

bool prefixMatch(const std::wstring &target, const std::wstring &prefix,
                 std::size_t *length) {
    if (target.size() < prefix.size() ||
        _wcsnicmp(target.c_str(), prefix.c_str(), prefix.size()) != 0)
        return false;
    if (target.size() != prefix.size() && target[prefix.size()] != L'\\' &&
        target[prefix.size()] != L'/') return false;
    *length = prefix.size();
    return true;
}

}  // namespace kiki::native::relink::detail
