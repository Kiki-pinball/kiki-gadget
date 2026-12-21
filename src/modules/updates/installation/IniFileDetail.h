#pragma once

/* Format-preserving sidecar INI editing internals shared by IniBoolean.cpp
 * and IniValue.cpp. Both writers must leave every unrelated line, comment
 * and blank byte exactly as the user wrote it, so they share one locate and
 * one splice rather than two drifting copies. Header-inline keeps the two
 * translation units under the repository line cap without a third object. */

#include "../../../platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace kiki::native::maintenance::detail {

inline void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

inline std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char character) {
                       return static_cast<char>(std::tolower(character));
                   });
    return value;
}

inline std::string_view trim(std::string_view value) {
    while (!value.empty() &&
           std::isspace(static_cast<unsigned char>(value.front())))
        value.remove_prefix(1);
    while (!value.empty() &&
           std::isspace(static_cast<unsigned char>(value.back())))
        value.remove_suffix(1);
    return value;
}

inline bool readSmallFile(const std::wstring &path, std::string *bytes,
                          std::wstring *error) {
    std::ifstream input(std::filesystem::path(path), std::ios::binary);
    if (!input) {
        setError(error, L"Cannot open " + path + L" for reading.");
        return false;
    }
    input.seekg(0, std::ios::end);
    const std::streamoff size = input.tellg();
    if (size < 0 || size > 4 * 1024 * 1024) {
        setError(error, L"The INI file is too large to edit safely.");
        return false;
    }
    input.seekg(0, std::ios::beg);
    bytes->assign(std::istreambuf_iterator<char>(input), {});
    /* UTF-16 sidecars carry NUL bytes; an edit would corrupt them. */
    if (bytes->find('\0') != std::string::npos) {
        setError(error, L"The INI file encoding is not supported.");
        return false;
    }
    return true;
}

inline bool writeReplacement(const std::wstring &path, const std::string &bytes,
                             std::wstring *error) {
    const std::filesystem::path target(path);
    const std::filesystem::path temporary = target.parent_path() /
        (target.filename().wstring() + L".kiki-write.tmp");
    std::error_code failure;
    std::filesystem::remove(temporary, failure);
    {
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output || !output.write(bytes.data(), bytes.size()) ||
            !output.flush()) {
            std::filesystem::remove(temporary, failure);
            setError(error, L"Cannot write the temporary INI file.");
            return false;
        }
    }
    if (!MoveFileExW(temporary.c_str(), target.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD code = GetLastError();
        std::filesystem::remove(temporary, failure);
        setError(error, L"Cannot replace " + path + L": " +
                            windowsError(code));
        return false;
    }
    return true;
}

struct IniLocation {
    bool sectionFound = false;
    size_t sectionEnd = std::string::npos;
    size_t keyStart = std::string::npos;
    size_t keyEnd = std::string::npos;
    /* The trimmed text after '=' of the last matching key line, kept raw so
     * a string value may legally contain ';' or '#'; boolean interpretation
     * (including inline-comment stripping) stays with the boolean reader. */
    std::string rawValue;
    std::vector<std::pair<size_t, size_t>> keyLines;
};

inline IniLocation locate(std::string_view bytes,
                          const std::string &wantedSection,
                          const std::string &wantedKey) {
    IniLocation result;
    bool inSection = false;
    const std::string normalizedSection = lower(wantedSection);
    const std::string normalizedKey = lower(wantedKey);
    size_t start = 0;
    while (start <= bytes.size()) {
        size_t lineEnd = bytes.find('\n', start);
        if (lineEnd == std::string_view::npos) lineEnd = bytes.size();
        size_t contentEnd = lineEnd;
        if (contentEnd > start && bytes[contentEnd - 1] == '\r') --contentEnd;
        const std::string_view line = bytes.substr(start, contentEnd - start);
        auto clean = trim(line);
        if (start == 0 && clean.substr(0, 3) == "\xEF\xBB\xBF") clean.remove_prefix(3);
        if (clean.size() >= 2 && clean.front() == '[' &&
            clean.back() == ']') {
            const std::string name = lower(std::string(
                trim(clean.substr(1, clean.size() - 2))));
            if (inSection) result.sectionEnd = start;
            inSection = name == normalizedSection;
            if (inSection) {
                result.sectionFound = true;
                result.sectionEnd = lineEnd < bytes.size() ? lineEnd + 1
                                                           : lineEnd;
            }
        } else if (inSection && !clean.empty() && clean.front() != ';' &&
                   clean.front() != '#') {
            const size_t equal = line.find('=');
            if (equal != std::string_view::npos &&
                lower(std::string(trim(line.substr(0, equal)))) == normalizedKey) {
                result.keyStart = start;
                result.keyEnd = lineEnd < bytes.size() ? lineEnd + 1 : lineEnd;
                result.keyLines.emplace_back(result.keyStart, result.keyEnd);
                result.rawValue = std::string(trim(line.substr(equal + 1)));
            }
        }
        if (inSection)
            result.sectionEnd = lineEnd < bytes.size() ? lineEnd + 1 : lineEnd;
        if (lineEnd == bytes.size()) break;
        start = lineEnd + 1;
    }
    return result;
}

/* The dominant existing line ending wins; a fresh sidecar is a Windows
 * file, matching the profile sidecar writer. */
inline std::string newlineOf(const std::string &bytes) {
    if (bytes.empty()) return "\r\n";
    return bytes.find("\r\n") != std::string::npos ? "\r\n" : "\n";
}

/* Replaces the effective key line in place, collapses duplicates, appends to
 * the existing section, or appends a new section, touching nothing else. */
inline void spliceSetting(std::string *bytes, const IniLocation &found,
                          const std::string &section,
                          const std::string &setting,
                          const std::string &newline) {
    if (found.keyStart != std::string::npos) {
        bytes->replace(found.keyStart, found.keyEnd - found.keyStart, setting);
        for (auto duplicate = found.keyLines.rbegin() + 1;
             duplicate != found.keyLines.rend(); ++duplicate)
            bytes->erase(duplicate->first, duplicate->second - duplicate->first);
    } else if (found.sectionFound) {
        bytes->insert(found.sectionEnd, setting);
    } else {
        if (!bytes->empty() && bytes->back() != '\n') *bytes += newline;
        if (!bytes->empty()) *bytes += newline;
        *bytes += "[" + section + "]" + newline + setting;
    }
}

}  // namespace kiki::native::maintenance::detail
