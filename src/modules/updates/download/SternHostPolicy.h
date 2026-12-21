#pragma once

#include <cwctype>
#include <string>
#include <string_view>

namespace kiki::native::download_detail {

inline std::wstring normalizedHost(std::wstring_view host) {
    while (!host.empty() && host.back() == L'.') host.remove_suffix(1);
    std::wstring normalized;
    normalized.reserve(host.size());
    for (wchar_t character : host)
        normalized.push_back(
            static_cast<wchar_t>(std::towlower(character)));
    return normalized;
}

inline bool sameOrSubdomain(std::wstring_view host,
                            std::wstring_view domain) {
    return host == domain ||
        (host.size() > domain.size() &&
         host[host.size() - domain.size() - 1] == L'.' &&
         host.substr(host.size() - domain.size()) == domain);
}

/* This is the final outbound boundary for Gadget. Insider Connected never
 * uses the downloader, but keeping the Stern deny rule here also prevents a
 * custom update feed or a future UI action from contacting Stern. */
inline bool isBlockedSternHost(std::wstring_view host) {
    constexpr std::wstring_view amazonSuffix = L".amazonaws.com";
    const std::wstring normalized = normalizedHost(host);
    if (sameOrSubdomain(normalized, L"sternpinball.com") ||
        sameOrSubdomain(normalized, L"sternpinball.io"))
        return true;
    return normalized.rfind(L"stern-static-prod.", 0) == 0 &&
           normalized.size() > amazonSuffix.size() &&
           std::wstring_view(normalized).substr(
               normalized.size() - amazonSuffix.size()) == amazonSuffix;
}

}  // namespace kiki::native::download_detail
