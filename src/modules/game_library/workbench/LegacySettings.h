#pragma once

// Settings written by older builds and the edition's own legacy option names.
// Pure apart from legacyTableFileKeys, which reads one INI section.
//
// An edition supplies rows through KIKI_RUNTIME_OPTION_CATALOG, a file of
//   KIKI_OPTION_ALIAS(L"CANONICAL", L"LEGACY")  older saved name of an option
//   KIKI_OPTION_STRIP(L"NAME")                  key the launch copy must drop
// The public edition supplies none.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cwchar>
#include <cwctype>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::workbench::legacy {

struct OptionAlias {
    const wchar_t *canonical;
    const wchar_t *legacy;
};

#define KIKI_OPTION_ALIAS(canonical, legacy) {canonical, legacy},
#define KIKI_OPTION_STRIP(name)
inline constexpr OptionAlias kEditionAliases[] = {
#ifdef KIKI_RUNTIME_OPTION_CATALOG
#include KIKI_RUNTIME_OPTION_CATALOG
#endif
    {nullptr, nullptr},
};
#undef KIKI_OPTION_ALIAS
#undef KIKI_OPTION_STRIP

#define KIKI_OPTION_ALIAS(canonical, legacy)
#define KIKI_OPTION_STRIP(name) name,
inline constexpr const wchar_t *kEditionStripped[] = {
#ifdef KIKI_RUNTIME_OPTION_CATALOG
#include KIKI_RUNTIME_OPTION_CATALOG
#endif
    nullptr,
};
#undef KIKI_OPTION_ALIAS
#undef KIKI_OPTION_STRIP

inline constexpr wchar_t kTopperOption[] = L"KIKI_RUNTIME_OPTIONAL_FEATURE_TOPPER";

// The canonical name followed by every older name the edition still reads.
inline std::vector<std::wstring_view> optionNames(std::wstring_view canonical) {
    std::vector<std::wstring_view> names{canonical};
    for (const OptionAlias &alias : kEditionAliases)
        if (alias.canonical && canonical == alias.canonical) names.push_back(alias.legacy);
    return names;
}

// The first older name of an option, or nullptr.
inline const wchar_t *legacyOptionName(std::wstring_view canonical) {
    for (const OptionAlias &alias : kEditionAliases)
        if (alias.canonical && canonical == alias.canonical) return alias.legacy;
    return nullptr;
}

// Keys removed from the launch copy of the user's runtime options.
inline std::vector<std::wstring_view> launchStrippedOptions() {
    std::vector<std::wstring_view> names{L"KIKI_WINDOWS_TIMER_POLICY", L"KIKI_SPIKE2_VIDEO"};
    for (const wchar_t *name : kEditionStripped)
        if (name) names.push_back(name);
    return names;
}

inline bool optionSeparator(wchar_t value) {
    return !value || value == L',' || value == L';' || std::iswspace(value) != 0;
}

// Last on/off value of any of `names`: 1, 0, or -1 when absent or unclear.
inline int managedOptionState(const std::wstring &text,
                              const std::vector<std::wstring_view> &names) {
    int state = -1;
    size_t begin = 0;
    while (begin < text.size()) {
        while (begin < text.size() && optionSeparator(text[begin])) ++begin;
        size_t end = begin;
        while (end < text.size() && !optionSeparator(text[end])) ++end;
        if (end == begin) break;
        const std::wstring token = text.substr(begin, end - begin);
        const size_t equals = token.find(L'=');
        const std::wstring_view name = std::wstring_view(token).substr(0, equals);
        if (std::find(names.begin(), names.end(), name) != names.end()) {
            std::wstring value = equals == std::wstring::npos ? L"1" : token.substr(equals + 1);
            std::transform(value.begin(), value.end(), value.begin(),
                           [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
            if (value.empty() || value == L"1" || value == L"on" || value == L"yes" ||
                value == L"true")
                state = 1;
            else if (value == L"0" || value == L"off" || value == L"no" || value == L"false")
                state = 0;
        }
        begin = end;
    }
    return state;
}

inline bool sameOptionName(std::wstring_view left, std::wstring_view right, bool ignoreCase) {
    if (left.size() != right.size()) return false;
    if (!ignoreCase) return left == right;
    for (size_t i = 0; i < left.size(); ++i)
        if (std::towupper(left[i]) != std::towupper(right[i])) return false;
    return true;
}

/* `text` without any token named in `names`; separators are kept. Launch
 * filtering ignores case: Windows environment names do. */
inline std::wstring withoutOptions(const std::wstring &text,
                                   const std::vector<std::wstring_view> &names,
                                   bool ignoreCase = false) {
    std::wstring result;
    size_t begin = 0;
    while (begin < text.size()) {
        if (optionSeparator(text[begin])) {
            result += text[begin++];
            continue;
        }
        size_t end = begin;
        while (end < text.size() && !optionSeparator(text[end])) ++end;
        const size_t equals = text.find(L'=', begin);
        const size_t nameEnd = equals < end ? equals : end;
        const auto name = std::wstring_view(text).substr(begin, nameEnd - begin);
        if (std::none_of(names.begin(), names.end(), [&](std::wstring_view candidate) {
                return sameOptionName(name, candidate, ignoreCase);
            }))
            result.append(text, begin, end - begin);
        begin = end;
    }
    while (!result.empty() && std::iswspace(result.back())) result.pop_back();
    return result;
}

/* A retired per-game "<game>_table_file" key. Numbered keys belong to the
 * current game selections ("game_selection_0_table_file") and are not
 * legacy choices. */
inline bool legacyTableFileKey(std::wstring_view key) {
    constexpr std::wstring_view suffix = L"_table_file";
    if (key.size() <= suffix.size()) return false;
    const auto tail = key.substr(key.size() - suffix.size());
    for (size_t i = 0; i < suffix.size(); ++i)
        if (std::towlower(tail[i]) != suffix[i]) return false;
    size_t start = 0;
    while (start < key.size()) {
        size_t end = key.find(L'_', start);
        if (end == std::wstring_view::npos) end = key.size();
        const auto part = key.substr(start, end - start);
        if (!part.empty() && std::all_of(part.begin(), part.end(),
                                         [](wchar_t c) { return c >= L'0' && c <= L'9'; }))
            return false;
        start = end + 1;
    }
    return true;
}

// Every key name in `section`, read whole however long the list is.
inline std::vector<std::wstring> sectionKeys(const std::wstring &configFile,
                                             const wchar_t *section,
                                             DWORD initialChars = 4096) {
    std::vector<wchar_t> buffer(std::max<DWORD>(initialChars, 4));
    DWORD length = 0;
    for (;;) {
        length = GetPrivateProfileStringW(section, nullptr, L"", buffer.data(),
                                          static_cast<DWORD>(buffer.size()),
                                          configFile.c_str());
        // A truncated list returns size - 2; grow and read again.
        if (length + 2 < buffer.size() || buffer.size() >= (1u << 24)) break;
        buffer.resize(buffer.size() * 2);
    }
    std::vector<std::wstring> keys;
    for (const wchar_t *key = buffer.data(); key < buffer.data() + length && *key;
         key += std::wcslen(key) + 1)
        keys.emplace_back(key);
    return keys;
}

inline std::vector<std::wstring> legacyTableFileKeys(const std::wstring &configFile,
                                                     DWORD initialChars = 4096) {
    std::vector<std::wstring> keys;
    for (std::wstring &key : sectionKeys(configFile, L"workbench", initialChars))
        if (legacyTableFileKey(key)) keys.push_back(std::move(key));
    return keys;
}

}  // namespace kiki::native::workbench::legacy
