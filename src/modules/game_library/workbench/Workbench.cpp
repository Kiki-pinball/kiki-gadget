#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "WorkbenchDetail.h"

#include "modules/game_library/stern/SternReleaseCatalog.h"
#include "../../../core/SignedUpdateContract.h"

#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <vector>

namespace fs = std::filesystem;

namespace kiki::native::workbench::detail {
void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

std::wstring iniValue(const PortablePaths &paths, const wchar_t *key,
                      const std::wstring &fallback) {
    std::vector<wchar_t> buffer(32768);
    const DWORD length = GetPrivateProfileStringW(
        L"workbench", key, fallback.c_str(), buffer.data(),
        static_cast<DWORD>(buffer.size()), paths.configFile.c_str());
    return std::wstring(buffer.data(), length);
}

std::wstring sectionSegment(std::wstring_view value) {
    std::wstring result;
    for (wchar_t c : value) {
        if (std::iswalnum(c) || c == L'-' || c == L'_')
            result.push_back(std::towlower(c));
        else if (result.empty() || result.back() != L'-')
            result.push_back(L'-');
    }
    while (!result.empty() && result.back() == L'-') result.pop_back();
    return result.empty() ? L"global" : result;
}

std::wstring placementSection(std::wstring_view scope,
                              std::wstring_view name) {
    return L"window." + sectionSegment(scope) + L"." + sectionSegment(name);
}

int iniInteger(const PortablePaths &paths, const std::wstring &section,
               const wchar_t *key, int fallback) {
    return static_cast<int>(GetPrivateProfileIntW(
        section.c_str(), key, fallback, paths.configFile.c_str()));
}

bool writeSectionIni(const PortablePaths &paths, const std::wstring &section,
                     const wchar_t *key, const std::wstring &value,
                     std::wstring *error) {
    if (WritePrivateProfileStringW(section.c_str(), key, value.c_str(),
                                   paths.configFile.c_str()))
        return true;
    setError(error, L"Cannot save window configuration: " +
                        windowsError(GetLastError()));
    return false;
}

bool writeIni(const PortablePaths &paths, const wchar_t *key,
              const std::wstring &value, std::wstring *error) {
    // A missing key must still be written when its desired value is empty:
    // readers may supply a nonempty default. Choose a different fallback in
    // each case, and never trust a possibly truncated profile read.
    const auto existing = iniValue(paths, key, value.empty() ? L"missing" : L"");
    if (value.size() < 32767 && existing == value) return true;
    if (WritePrivateProfileStringW(L"workbench", key, value.c_str(),
                                   paths.configFile.c_str()))
        return true;
    setError(error, L"Cannot save workbench configuration: " +
                        windowsError(GetLastError()));
    return false;
}

std::wstring trim(std::wstring value) {
    while (!value.empty() && std::iswspace(value.front())) value.erase(value.begin());
    while (!value.empty() && std::iswspace(value.back())) value.pop_back();
    return value;
}

std::wstring lower(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t c) { return std::towlower(c); });
    return value;
}

std::wstring htmlText(std::string_view html) {
    std::wstring result;
    bool tag = false;
    for (size_t index = 0; index < html.size(); ++index) {
        const char c = html[index];
        if (c == '<') { tag = true; continue; }
        if (c == '>') { tag = false; result.push_back(L' '); continue; }
        if (tag) continue;
        if (c == '&') {
            const size_t end = html.find(';', index + 1);
            if (end != std::string_view::npos && end - index < 12) {
                const std::string_view entity = html.substr(index, end - index + 1);
                if (entity == "&amp;") result.push_back(L'&');
                else if (entity == "&ndash;" || entity == "&mdash;") result.push_back(L'-');
                else if (entity == "&nbsp;") result.push_back(L' ');
                else if (entity == "&eacute;") result.push_back(L'é');
                else if (entity == "&Eacute;") result.push_back(L'É');
                else if (entity == "&rsquo;") result.push_back(L'’');
                index = end;
                continue;
            }
        }
        if (static_cast<unsigned char>(c) < 0x80) result.push_back(c);
        else {
            size_t end = index + 1;
            while (end < html.size() &&
                   (static_cast<unsigned char>(html[end]) & 0xc0) == 0x80)
                ++end;
            result += wide(std::string(html.substr(index, end - index)));
            index = end - 1;
        }
    }
    std::wstring compact;
    bool space = true;
    for (wchar_t c : result) {
        if (std::iswspace(c)) {
            if (!space) compact.push_back(L' ');
            space = true;
        } else {
            compact.push_back(c);
            space = false;
        }
    }
    return trim(compact);
}

bool versionAt(std::wstring_view text, size_t position, size_t *end,
               std::wstring *version) {
    if (position >= text.size() ||
        (text[position] != L'v' && text[position] != L'V')) return false;
    size_t cursor = position + 1;
    const size_t start = cursor;
    unsigned dots = 0;
    while (cursor < text.size() &&
           (std::iswdigit(text[cursor]) || text[cursor] == L'.')) {
        if (text[cursor] == L'.') ++dots;
        ++cursor;
    }
    if (cursor == start || dots < 1) return false;
    *version = std::wstring(text.substr(start, cursor - start));
    while (!version->empty() && version->back() == L'.') version->pop_back();
    *end = cursor;
    return !version->empty();
}

std::wstring utcTimestamp() {
    SYSTEMTIME time{};
    GetSystemTime(&time);
    wchar_t buffer[32]{};
    swprintf_s(buffer, L"%04u-%02u-%02uT%02u:%02u:%02uZ", time.wYear,
               time.wMonth, time.wDay, time.wHour, time.wMinute, time.wSecond);
    return buffer;
}

std::wstring safeSegment(std::wstring value) {
    value = trim(value);
    for (wchar_t &c : value) {
        if (!(std::iswalnum(c) || c == L' ' || c == L'-' || c == L'_')) c = L'-';
    }
    while (!value.empty() && (value.back() == L' ' || value.back() == L'.'))
        value.pop_back();
    return value.empty() ? L"Kiki Table" : value;
}

std::wstring displayName(std::wstring value) {
    const std::wstring identity = lower(value);
    const stern::Match catalogMatch = stern::matchRelease(identity);
    if (catalogMatch.exact && catalogMatch.release)
        return stern::folderName(*catalogMatch.release);
    bool capitalize = true;
    for (wchar_t &c : value) {
        if (c == L'_') c = L' ';
        if (capitalize && std::iswalpha(c)) c = std::towupper(c);
        capitalize = c == L' ' || c == L'-';
    }
    return safeSegment(value);
}

std::wstring catalogKey(std::wstring value) {
    value = lower(value);
    std::wstring output;
    bool spaced = true;
    for (wchar_t c : value) {
        if (c == L'é' || c == L'è' || c == L'ê') c = L'e';
        if (c == L'’') c = L'\'';
        if (c == L'_') c = L' ';
        if (std::iswalnum(c) || c == L'\'') {
            output.push_back(c);
            spaced = false;
        } else if (!spaced) {
            output.push_back(L' ');
            spaced = true;
        }
    }
    return trim(output);
}


}  // namespace kiki::native::workbench::detail
