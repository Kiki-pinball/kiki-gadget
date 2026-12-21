#pragma once
#include <string>
#include <string_view>
#include <cwctype>

namespace kiki::native::web_download {
// Exact HTTPS authorities only. Preserve the fragment: it can contain MEGA's
// decryption key and must never be stripped, decoded, or written to a log.
inline bool megaAddress(std::wstring_view url) {
    if (url.substr(0, 8) != L"https://") return false;
    for (auto c : url) if (c <= 32 || c == L'\\' || c == 127) return false;
    const auto end = url.find_first_of(L"/?#", 8);
    auto host = std::wstring(url.substr(8, end == url.npos ? end : end - 8));
    for (auto &c : host) c = static_cast<wchar_t>(towlower(c));
    return host == L"mega.nz" || host == L"www.mega.nz" ||
           host == L"mega.co.nz" || host == L"www.mega.co.nz";
}
inline bool megaLink(std::wstring_view url) {
    if (!megaAddress(url)) return false;
    const auto start = url.find_first_of(L"/?#", 8);
    if (start == url.npos) return false;
    auto path = url.substr(start);
    if (path.substr(0, 6) == L"/file/" && path.size() > 6) return true;
    if (path.substr(0, 8) == L"/folder/" && path.size() > 8) return true;
    if (path.substr(0, 1) == L"/") path.remove_prefix(1);
    return (path.substr(0, 2) == L"#!" && path.size() > 2) ||
           (path.substr(0, 3) == L"#F!" && path.size() > 3) ||
           (path.substr(0, 3) == L"#P!" && path.size() > 3);
}
} // namespace kiki::native::web_download
