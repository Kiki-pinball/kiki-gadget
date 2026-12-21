#include "TableScript.h"
#include <algorithm>
#include <fstream>
#include <map>
#include <set>
#include <string_view>
#include <vector>

namespace kiki::native::table_script {
namespace {
// Scan ASCII keywords without recursive regex matching, even on multi-megabyte lines.
constexpr auto npos = std::string_view::npos;
char lowerChar(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; }
std::string lower(std::string value) {
    for (auto &c : value) c = lowerChar(c);
    return value;
}
bool blank(char c) { return c == ' ' || (c >= '\t' && c <= '\r'); }
bool digit(char c) { return c >= '0' && c <= '9'; }
bool letter(char c) { c = lowerChar(c); return (c >= 'a' && c <= 'z') || c == '_'; }
bool word(char c) { return letter(c) || digit(c); }
size_t skipBlank(std::string_view s, size_t i) {
    while (i < s.size() && blank(s[i])) ++i;
    return i;
}
// Matches a lowercase keyword at i, ignoring case.
bool at(std::string_view s, size_t i, std::string_view keyword) {
    if (i > s.size() || s.size() - i < keyword.size()) return false;
    for (size_t k = 0; k < keyword.size(); ++k) if (lowerChar(s[i + k]) != keyword[k]) return false;
    return true;
}
bool contains(std::string_view s, std::string_view keyword) {
    for (size_t i = 0; i + keyword.size() <= s.size(); ++i) if (at(s, i, keyword)) return true;
    return false;
}
size_t identifierEnd(std::string_view s, size_t i) {
    if (i >= s.size() || !letter(s[i])) return i;
    while (++i < s.size() && word(s[i])) {}
    return i;
}
size_t commentStart(std::string_view line) {
    bool quoted = false;
    for (size_t i = 0; i < line.size(); ++i) {
        if (line[i] == '"') quoted = !quoted;
        if (!quoted && line[i] == '\'') return i;
    }
    return line.size();
}
// \s*(.+?)\s*$ after '=': the trimmed text, which cannot span a CR. A blank rest yields its last blank that is not a CR.
bool trailingValue(std::string_view rest, std::string *value) {
    const size_t first = skipBlank(rest, 0);
    size_t last = rest.size();
    while (last > first && blank(rest[last - 1])) --last;
    if (first < last) {
        if (rest.substr(first, last - first).find('\r') != npos) return false;
        *value = rest.substr(first, last - first);
        return true;
    }
    const size_t kept = rest.find_last_not_of('\r');
    if (kept == npos) return false;
    *value = rest.substr(kept, 1);
    return true;
}
// ^\s*Const\s+([A-Za-z_][A-Za-z_0-9]*)\s*=\s*(.+?)\s*$
bool constant(std::string_view line, std::string *name, std::string *value) {
    const size_t keyword = skipBlank(line, 0);
    if (!at(line, keyword, "const")) return false;
    const size_t start = skipBlank(line, keyword + 5), end = identifierEnd(line, start);
    if (start == keyword + 5 || end == start) return false;
    const size_t equals = skipBlank(line, end);
    if (equals >= line.size() || line[equals] != '=' || !trailingValue(line.substr(equals + 1), value)) return false;
    *name = line.substr(start, end - start);
    return true;
}
// ^\s*(?:Call\s+)?LoadKiki\s*\(?\s*(.+?)\s*\)?\s*$
bool call(std::string_view line, std::string *value) {
    size_t i = skipBlank(line, 0);
    if (at(line, i, "call") && i + 4 < line.size() && blank(line[i + 4])) i = skipBlank(line, i + 4);
    if (!at(line, i, "loadkiki")) return false;
    const auto tail = line.substr(i + 8);
    size_t first = skipBlank(tail, 0), last = tail.size();
    if (first < tail.size() && tail[first] == '(') first = skipBlank(tail, first + 1);
    while (last > 0 && blank(tail[last - 1])) --last;
    if (last > 0 && tail[last - 1] == ')') --last;
    while (last > 0 && blank(tail[last - 1])) --last;
    // Empty arguments still count as a declaration and prevent INI fallback.
    if (first >= last) { value->clear(); return true; }
    const auto argument = tail.substr(first, last - first);
    if (argument.find('\r') != npos) return false;
    *value = argument;
    return true;
}
// ^\s*[A-Za-z_][A-Za-z_0-9]*\.ProfileId\s*=\s*(.+?)\s*$
bool assignment(std::string_view line, std::string *value) {
    const size_t start = skipBlank(line, 0), end = identifierEnd(line, start);
    if (end == start || !at(line, end, ".profileid")) return false;
    const size_t equals = skipBlank(line, end + 10);
    return equals < line.size() && line[equals] == '=' && trailingValue(line.substr(equals + 1), value);
}
// \bLoadKiki\b|\.\s*ProfileId\b with string literals blanked.
bool references(std::string_view line, std::string &text) {
    text.assign(line);
    bool quoted = false;
    for (auto &c : text) { if (c == '"') quoted = !quoted; if (quoted || c == '"') c = ' '; }
    const auto bounded = [&](size_t end) { return end >= text.size() || !word(text[end]); };
    for (size_t i = 0; i < text.size(); ++i) {
        if (at(text, i, "loadkiki") && (i == 0 || !word(text[i - 1])) && bounded(i + 8)) return true;
        if (text[i] != '.') continue;
        const size_t name = skipBlank(text, i + 1);
        if (at(text, name, "profileid") && bounded(name + 9)) return true;
    }
    return false;
}
// ^[A-Za-z0-9_]+/[0-9]+(?:\.[0-9]+){1,3}$
bool validProfile(std::string_view profile) {
    const size_t slash = profile.find('/');
    if (slash == 0 || slash == npos || !std::all_of(profile.begin(), profile.begin() + slash, word)) return false;
    size_t dots = 0;
    for (size_t i = slash + 1;;) {
        const size_t dot = std::min(profile.find('.', i), profile.size());
        if (dot == i || !std::all_of(profile.begin() + i, profile.begin() + dot, digit)) return false;
        if (dot == profile.size()) return dots >= 1 && dots <= 3;
        ++dots;
        i = dot + 1;
    }
}
}

ScriptProfile scriptProfile(const std::string &script) {
    // A script that cannot be inspected may declare anything.
    if (script.size() > 4 * 1024 * 1024 || script.find('\0') != std::string::npos) return {{}, true};
    const std::string_view text = script;
    std::map<std::string, std::string> constants;
    std::vector<std::string> requests;
    std::string name, value, blanked;
    bool duplicate = false;
    for (size_t start = 0; start < text.size();) {
        const size_t newline = text.find('\n', start);
        const size_t end = newline == npos ? text.size() : newline;
        size_t content = start;
        if (!start && text.compare(0, 3, "\xEF\xBB\xBF") == 0) content += 3;
        auto line = text.substr(content, end - content);
        start = end + (newline != npos);
        // Every statement below starts with Const or names LoadKiki or ProfileId. Skip other lines without parsing.
        if (!contains(line, "loadkiki") && !contains(line, "profileid") && !at(line, skipBlank(line, 0), "const")) continue;
        line = line.substr(0, commentStart(line));
        const size_t statement = line.find_first_not_of(" \t\r");
        if (statement != npos && at(line, statement, "rem ")) continue;
        if (constant(line, &name, &value)) {
            if (!constants.emplace(lower(name), value).second) duplicate = true;
        } else if (call(line, &value) || assignment(line, &value)) {
            requests.push_back(value);
        } else if (references(line, blanked)) {
            // A conditional, colon-separated or computed identity is not an unambiguous static identity.
            return {{}, true};
        }
    }
    const ScriptProfile unresolved{{}, !requests.empty()};
    if (duplicate) return unresolved;
    ScriptProfile result = unresolved;
    for (auto value : requests) {
        std::set<std::string> visited;
        while (!(value.size() >= 2 && value.front() == '"' && value.back() == '"')) {
            const auto name = lower(value);
            if (!visited.insert(name).second || visited.size() > 8) return unresolved;
            const auto found = constants.find(name);
            if (found == constants.end()) return unresolved;
            value = found->second;
        }
        const auto profile = value.substr(1, value.size() - 2);
        if (!validProfile(profile) || (!result.profile.empty() && lower(result.profile) != lower(profile))) return unresolved;
        result.profile = profile;
    }
    return result;
}

std::string profileFromScript(const std::string &script) { return scriptProfile(script).profile; }

std::filesystem::path localOverride(const std::filesystem::path &table) {
    if (table.empty()) return {};
    auto file = table; file.replace_extension(L".vbs");
    const auto folder = table.parent_path();
    for (const auto &candidate : {file, folder / (folder.filename().wstring() + L".vbs")}) {
        std::error_code ec;
        if (std::filesystem::exists(candidate, ec) || ec) return candidate;
    }
    return {};
}

bool readLocalOverride(const std::filesystem::path &table, std::string *script, std::wstring *error) {
    const auto path = localOverride(table);
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (!script || path.empty() || ec || size > 4 * 1024 * 1024) {
        if (error) *error = L"The table script override could not be read safely.";
        return false;
    }
    std::ifstream input(path, std::ios::binary);
    script->assign(std::istreambuf_iterator<char>(input), {});
    if (!input || script->size() != size) {
        if (error) *error = L"The table script override could not be read completely.";
        return false;
    }
    if (error) error->clear();
    return true;
}

std::string profileFromLocalOverride(const std::filesystem::path &table) {
    std::string script;
    return readLocalOverride(table, &script, nullptr) ? profileFromScript(script) : std::string();
}
}  // namespace kiki::native::table_script
