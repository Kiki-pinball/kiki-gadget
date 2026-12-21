#pragma once
#include <algorithm>
#include <cwctype>
#include <string>
#include <string_view>

namespace kiki::launchpad::dashboard {
inline std::wstring normalizedGameSearch(std::wstring_view value) {
    const auto first = value.find_first_not_of(L" \t\r\n");
    if (first == value.npos) return {};
    const auto last = value.find_last_not_of(L" \t\r\n");
    std::wstring result(value.substr(first, last - first + 1));
    std::transform(result.begin(), result.end(), result.begin(),
        [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
    return result;
}
inline bool matchesGameSearch(std::wstring_view name, std::wstring_view query) {
    return normalizedGameSearch(name).find(normalizedGameSearch(query)) != std::wstring::npos;
}
}  // namespace kiki::launchpad::dashboard
