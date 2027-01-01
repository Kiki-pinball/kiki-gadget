#include "TableIntegration.h"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <map>
#include <set>

namespace kiki::native::table_script {
const wchar_t *integrationLabel(Integration integration, RomRequirement requirement) {
    if (integration == Integration::Kiki) return L"Kiki";
    if (integration == Integration::Vpmu) return L"VPMU";
    if (integration == Integration::Unknown) return L"Unknown";
    if (requirement == RomRequirement::Required) return L"PinMAME";
    if (requirement == RomRequirement::None) return L"Scripted";
    return L"Other";
}

namespace {
struct Token { std::string text; bool literal = false; };

std::vector<Token> tokens(const std::string &line) {
    std::vector<Token> result;
    for (size_t i = 0; i < line.size();) {
        const auto c = static_cast<unsigned char>(line[i]);
        if (!c) break;
        if (std::isspace(c)) { ++i; continue; }
        if (c == '\'') break;
        if (c == '"') {
            std::string value;
            for (++i; i < line.size(); ++i) {
                if (line[i] == '"') {
                    if (i + 1 < line.size() && line[i + 1] == '"') ++i;
                    else { ++i; break; }
                }
                value += static_cast<char>(std::tolower(static_cast<unsigned char>(line[i])));
            }
            result.push_back({std::move(value), true});
        } else if (std::isalpha(c) || c == '_') {
            std::string word;
            while (i < line.size() && (std::isalnum(static_cast<unsigned char>(line[i])) || line[i] == '_'))
                word += static_cast<char>(std::tolower(static_cast<unsigned char>(line[i++])));
            if (word == "rem" && (result.empty() || result.back().text == ":" || result.back().text == "then")) break;
            result.push_back({std::move(word), false});
        } else result.push_back({std::string(1, line[i++]), false});
    }
    return result;
}
}

Integration integrationFromScript(const std::string &script) {
    // Some exported VBS files retain the terminating NUL from the VPX stream.
    // Accept that terminator, but do not interpret binary/embedded-NUL content.
    const auto terminator = script.find('\0');
    if (script.empty() || script.size() > 4 * 1024 * 1024 || terminator == 0 ||
        (terminator != std::string::npos && script.find_first_not_of('\0', terminator) != std::string::npos))
        return Integration::Unknown;
    bool dynamicLoader = false;
    bool knownVpx = false;
    bool vpmu = false;
    std::istringstream input(script);
    std::string line;
    while (std::getline(input, line)) {
        if (line.compare(0, 3, "\xEF\xBB\xBF") == 0) line.erase(0, 3);
        const auto code = tokens(line);
        for (size_t i = 0; i < code.size(); ++i) {
            if (code[i].literal) continue;
            const auto &word = code[i].text;
            const bool declaration = i && (code[i - 1].text == "sub" || code[i - 1].text == "function");
            if (!declaration && (word == "loadvpm" || word == "loadvpinmame" || word == "loadem")) knownVpx = true;
            // The older VPMU stubs use VPX's ordinary dual-controller
            // loader. Only its system-script argument identifies VPMU.
            if (!declaration && word == "loadvpmalt") {
                knownVpx = true;
                size_t arg = i + 1;
                if (arg < code.size() && code[arg].text == "(") ++arg;
                if (arg + 2 < code.size() && code[arg + 1].text == "," && code[arg + 2].literal &&
                    (code[arg + 2].text == "spike2.vbs" || code[arg + 2].text == "cgc.vbs"))
                    vpmu = true;
            }
            if (!declaration && (word == "loadkiki" || word == "kikistartgame" || word == "kikiinit"))
                return Integration::Kiki;
            if (word == "createobject" || word == "getplugin" || word == "gettextfile") {
                size_t argument = i + 1;
                if (argument < code.size() && code[argument].text == "(") ++argument;
                if (argument < code.size() && code[argument].literal) {
                    const auto &value = code[argument].text;
                    // Keep scanning. Conversions may retain the old loader
                    // alongside the active Kiki controller.
                    if ((word == "createobject" && value == "vpmu.controller") ||
                        (word == "getplugin" && value == "vpmu")) vpmu = true;
                    if (word == "createobject" && (value == "vpinmame.controller" || value == "vpinspa.controller" || value == "b2s.server" || value == "vproc.controller")) knownVpx = true;
                    if ((word == "createobject" && value == "kiki.controller") ||
                        (word == "getplugin" && value == "kiki") ||
                        (word == "gettextfile" && (value == "kikicontroller.vbs" ||
                            (value.size() > 19 && value.substr(value.size() - 19) == "\\kikicontroller.vbs"))))
                        return Integration::Kiki;
                } else dynamicLoader = true;
            }
            if ((word == "executeglobal" || word == "execute") &&
                (i + 1 >= code.size() || code[i + 1].text != "gettextfile"))
                dynamicLoader = true;
        }
    }
    if (vpmu) return Integration::Vpmu;
    return dynamicLoader && !knownVpx ? Integration::Unknown : Integration::Vpx;
}

bool validRomName(const std::string &name) {
    if (name.empty() || name.size() > 80) return false;
    std::string lower = name;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return std::tolower(c); });
    if (lower == "con" || lower == "prn" || lower == "aux" || lower == "nul" ||
        (lower.size() == 4 && (lower.compare(0, 3, "com") == 0 || lower.compare(0, 3, "lpt") == 0) &&
         lower[3] >= '1' && lower[3] <= '9')) return false;
    return std::all_of(name.begin(), name.end(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-';
    });
}

PinMameRom pinMameRomFromScript(const std::string &script) {
    const auto integration = integrationFromScript(script);
    if (!runsInVpx(integration)) return {};
    bool pinMame = integration == Integration::Vpmu, ambiguous = false;
    std::map<std::string, Token> values;
    std::vector<Token> names;
    std::set<std::string> controllers;
    std::vector<std::pair<std::string, Token>> assignments;
    std::vector<std::string> candidates;
    const auto offer = [&candidates](const std::string &name) {
        if (validRomName(name) &&
            std::find(candidates.begin(), candidates.end(), name) == candidates.end())
            candidates.push_back(name);
    };
    std::istringstream input(script);
    std::string line;
    while (std::getline(input, line)) {
        const auto code = tokens(line);
        /* A Const statement declares a comma-separated list, so inside one a
         * comma ends an assignment the way ":" or end-of-line does. */
        const bool constList = std::any_of(code.begin(), code.end(), [](const Token &token) {
            return !token.literal && token.text == "const";
        });
        for (size_t i = 0; i < code.size(); ++i) {
            if (code[i].literal) continue;
            const auto &word = code[i].text;
            const bool declaration = i && (code[i - 1].text == "sub" || code[i - 1].text == "function");
            if (!declaration && (word == "loadvpm" || word == "loadvpmalt" || word == "loadvpinmame")) pinMame = true;
            if (word == "createobject") {
                auto argument = i + 1;
                if (argument < code.size() && code[argument].text == "(") ++argument;
                if (integration == Integration::Vpmu && i >= 2 && code[i - 1].text == "=" &&
                    argument < code.size() && code[argument].literal && code[argument].text == "vpmu.controller")
                    controllers.insert(code[i - 2].text);
                if (argument < code.size() && code[argument].literal &&
                    (code[argument].text == "vpinmame.controller" || code[argument].text == "vpinspa.controller")) pinMame = true;
            }
            if (i + 2 >= code.size() || code[i + 1].text != "=") continue;
            const bool simple = (i + 3 == code.size() || code[i + 3].text == ":" ||
                    (constList && code[i + 3].text == ",")) &&
                std::none_of(code.begin(), code.begin() + i, [](const Token &token) {
                    return !token.literal && (token.text == "if" || token.text == "elseif");
                });
            if (word == "cgamename" || (i && (code[i - 1].text == "const" ||
                    (constList && code[i - 1].text == ",")))) {
                const bool inserted = values.emplace(word, simple ? code[i + 2] : Token{"?", false}).second;
                if (!inserted) values[word] = {"?", false};
                if (word == "cgamename" && (!simple || !inserted)) ambiguous = true;
            }
            if (word == "cgamename" && simple && code[i + 2].literal) offer(code[i + 2].text);
            if (word == "gamename" && i && code[i - 1].text == ".") {
                pinMame = true;
                if (integration == Integration::Vpmu && i >= 2)
                    assignments.emplace_back(code[i - 2].text, simple ? code[i + 2] : Token{"?", false});
                if (simple) names.push_back(code[i + 2]);
                else ambiguous = true;
                if (simple && code[i + 2].literal) offer(code[i + 2].text);
            }
        }
    }
    if (!pinMame) return {RomRequirement::None, {}};
    // Converted tables may use cGameName for local scores, FlexDMD and a
    // forwarding property. Prefer assignments to the actual VPMU controller.
    std::vector<Token> explicitNames;
    for (const auto &[receiver, value] : assignments)
        if (controllers.count(receiver)) explicitNames.push_back(value);
    if (!explicitNames.empty()) {
        names = std::move(explicitNames);
        ambiguous = false;
        candidates.clear();
        for (const auto &value : names) if (value.literal) offer(value.text);
    }
    if (names.empty() && values.count("cgamename")) names.push_back(values.at("cgamename"));
    const PinMameRom unresolved{RomRequirement::Unknown, {}, candidates};
    if (ambiguous || names.empty()) return unresolved;
    std::string resolved;
    for (auto value : names) {
        std::set<std::string> visited;
        while (!value.literal) {
            if (!visited.insert(value.text).second || visited.size() > 16 || !values.count(value.text)) return unresolved;
            value = values.at(value.text);
        }
        if (!validRomName(value.text) || (!resolved.empty() && resolved != value.text)) return unresolved;
        resolved = value.text;
    }
    return {RomRequirement::Required, resolved, candidates};
}
} // namespace kiki::native::table_script
