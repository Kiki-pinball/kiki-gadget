#include "MediaCatalog.h"
#include <algorithm>
#include <cwctype>
#include <map>

namespace kiki::native::backglass::media_installation {
std::wstring stableSource(const std::wstring &url, bool asset) {
    if (url.size() > 8192 || std::any_of(url.begin(), url.end(),
        [](wchar_t c) { return c < 32 || c == 127; })) return {};
    if (url.rfind(L"drive:", 0) == 0) {
        const auto id = url.substr(6);
        return !id.empty() && id.find_first_not_of(L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") == std::wstring::npos
            ? url : std::wstring();
    }
    const auto scheme = url.find(L"://");
    if (scheme == std::wstring::npos) return {};
    auto prefix = url.substr(0, scheme);
    std::transform(prefix.begin(), prefix.end(), prefix.begin(), std::towlower);
    if (prefix != L"https" && prefix != L"http") return {};
    const auto pathStart = url.find_first_of(L"/?#", scheme + 3);
    auto authority = url.substr(scheme + 3, pathStart == std::wstring::npos ? pathStart : pathStart - scheme - 3);
    if (authority.empty() || authority.find(L'@') != std::wstring::npos) return {};
    std::transform(authority.begin(), authority.end(), authority.begin(), std::towlower);
    const auto query = url.find(L'?', scheme + 3), fragment = url.find(L'#', scheme + 3);
    const auto pathEnd = std::min(query, fragment);
    const auto path = pathStart == std::wstring::npos ? L"/" : url.substr(pathStart, pathEnd - pathStart);
    std::wstring result = prefix + L"://" + authority + path;
    if (query == std::wstring::npos || query > fragment) return result;
    // Invision's friendly-route form is index.php?/files/file/<id>-name/.
    const auto parameters = url.substr(query + 1, fragment == std::wstring::npos ? fragment : fragment - query - 1);
    if (parameters.rfind(L"/files/file/", 0) == 0)
        result += L"?" + parameters.substr(0, parameters.find(L'&'));
    std::map<std::wstring, std::wstring> ids;
    for (size_t at = 0; at < parameters.size();) {
        const auto end = parameters.find(L'&', at);
        const auto part = parameters.substr(at, end == std::wstring::npos ? end : end - at);
        const auto equal = part.find(L'=');
        const auto key = part.substr(0, equal);
        const auto value = equal == std::wstring::npos ? std::wstring() : part.substr(equal + 1);
        // Persist only numeric file identifiers, never arbitrary query values.
        if ((key == L"showfile" || (asset && (key == L"r" || key == L"file" || key == L"fileid"))) &&
            !value.empty() && value.find_first_not_of(L"0123456789") == std::wstring::npos) ids[key] = value;
        if (end == std::wstring::npos) break;
        at = end + 1;
    }
    for (const auto &[key, value] : ids)
        result += (result.find(L'?') == std::wstring::npos ? L"?" : L"&") + key + L"=" + value;
    return result;
}

Source stableSource(const Source &source) {
    const auto download = stableSource(source.download, true);
    const auto row = stableSource(source.row.empty() ? source.download : source.row);
    return {download, row};
}
} // namespace kiki::native::backglass::media_installation
