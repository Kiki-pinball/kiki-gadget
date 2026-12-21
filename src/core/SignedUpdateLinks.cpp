#include "SignedUpdateDetail.h"

#include <algorithm>

namespace kiki::native::update {

bool parseBoundLink(const std::wstring &text, BoundLink *link,
                    std::wstring *error) {
    if (!link) return false;
    *link = {};
    const size_t fragment = text.find(L'#');
    if (fragment == std::wstring::npos ||
        text.find(L'#', fragment + 1) != std::wstring::npos) {
        detail::setError(
            error, L"The update link must end with #sha256=<64 hex characters>.");
        return false;
    }
    const std::wstring request = text.substr(0, fragment);
    const std::wstring binding = text.substr(fragment + 1);
    constexpr wchar_t prefix[] = L"sha256=";
    if (binding.rfind(prefix, 0) != 0 || binding.size() != 7 + 64 ||
        !std::all_of(binding.begin() + 7, binding.end(), [](wchar_t character) {
            return (character >= L'0' && character <= L'9') ||
                   (character >= L'a' && character <= L'f') ||
                   (character >= L'A' && character <= L'F');
        }) ||
        !detail::validHttpsUrl(request)) {
        detail::setError(
            error,
            L"The update link must be an HTTPS URL ending with #sha256=<64 hex characters>.");
        return false;
    }
    link->requestUrl = detail::normalizedDownloadUrl(request);
    link->envelopeSha256.reserve(64);
    for (wchar_t character : binding.substr(7))
        link->envelopeSha256.push_back(static_cast<char>(
            character >= L'A' && character <= L'F' ? character + 32 : character));
    if (error) error->clear();
    return true;
}

bool parseSignedFeedLink(const std::wstring &text, BoundLink *link,
                         std::wstring *error) {
    if (!link) return false;
    if (text.find(L'#') != std::wstring::npos)
        return parseBoundLink(text, link, error);
    *link = {};
    if (!detail::validHttpsUrl(text)) {
        detail::setError(error, L"The signed update feed must be an HTTPS URL.");
        return false;
    }
    link->requestUrl = detail::normalizedDownloadUrl(text);
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::update
