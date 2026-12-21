#include "TableAuthoring.h"
#include "TableAuthoringGuide.h"
#include "modules/vpx/table_script/TableScript.h"
#include "platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <cctype>
#include <regex>
#include <sstream>
#include <vector>

namespace kiki::gadget::table_authoring {
namespace {
struct Finding {
    const char *title;
    const char *advice;
    std::vector<unsigned> lines;
};

// Blank comments and string contents without disturbing line numbers. REM is
// a comment only at a statement boundary; colons inside strings stay blank.
std::string codeOnly(const std::string &script) {
    std::string result;
    result.reserve(script.size());
    bool quoted = false, comment = false, statement = true;
    for (size_t i = 0; i < script.size(); ++i) {
        const unsigned char ch = static_cast<unsigned char>(script[i]);
        if (ch == '\n' || ch == '\r') {
            result += static_cast<char>(ch);
            quoted = comment = false; statement = true;
        } else if (comment) {
            result += ' ';
        } else if (quoted) {
            result += ' ';
            if (ch == '"') {
                if (i + 1 < script.size() && script[i + 1] == '"') { result += ' '; ++i; }
                else quoted = false;
            }
        } else if (ch == '"') {
            quoted = true; statement = false; result += ' ';
        } else if (ch == '\'') {
            comment = true; result += ' ';
        } else {
            const auto lower = static_cast<char>(std::tolower(ch));
            if (statement && lower == 'r' && i + 2 < script.size() &&
                std::tolower(static_cast<unsigned char>(script[i + 1])) == 'e' &&
                std::tolower(static_cast<unsigned char>(script[i + 2])) == 'm' &&
                (i + 3 == script.size() || std::isspace(static_cast<unsigned char>(script[i + 3])))) {
                comment = true; result += ' ';
            } else {
                result += lower;
                if (ch == ':') statement = true;
                else if (!std::isspace(ch)) statement = false;
            }
        }
    }
    return result;
}

bool containsToken(const std::string &line, const std::string &token) {
    size_t offset = 0;
    auto identifier = [](unsigned char c) { return std::isalnum(c) || c == '_'; };
    while ((offset = line.find(token, offset)) != std::string::npos) {
        const auto end = offset + token.size();
        if ((!offset || !identifier(static_cast<unsigned char>(line[offset - 1]))) &&
            (end == line.size() || !identifier(static_cast<unsigned char>(line[end])))) return true;
        offset = end;
    }
    return false;
}
}

std::string reviewScript(const std::string &script) {
    Finding lifecycle{"Ball creation or deletion", "Prefer saved editor Ball objects and a physical trough; retain the same balls through play.", {}};
    Finding relocation{"ActiveBall coordinate checks or assignments", "Inspect assignments for visible teleporting. Use the existing collidable geometry and physical subways.", {}};
    Finding display{"Scripted display references", "For a ROM conversion, retire the old scripted score display and its update timers.", {}};
    Finding automation{"Automatic player exit", "Remove test-only exits from the normal playable table.", {}};
    Finding polling{"Timer interval assignments", "Check for duplicate polling, excessive tick rates and expensive work in timer handlers.", {}};
    const std::regex relocate(R"(\bactiveball\s*\.\s*(x|y|z)\s*=)");
    std::istringstream input(codeOnly(script));
    std::string line;
    unsigned number = 0;
    while (std::getline(input, line)) {
        ++number;
        if (containsToken(line, "createball") || containsToken(line, "createballs") ||
            containsToken(line, "createsizedball") || containsToken(line, "createsizedballwithmass") ||
            containsToken(line, "destroyball")) lifecycle.lines.push_back(number);
        if (std::regex_search(line, relocate)) relocation.lines.push_back(number);
        if (containsToken(line, "flexdmd") || containsToken(line, "ultradmd")) display.lines.push_back(number);
        if (containsToken(line, "quitplayer")) automation.lines.push_back(number);
        if (containsToken(line, "timerinterval") && line.find('=') != std::string::npos) polling.lines.push_back(number);
    }
    std::ostringstream out;
    out << "SCRIPT REVIEW\nReferences below are review prompts, including dormant routines. "
           "They do not prove that code runs or that a mechanism is broken.\n";
    bool any = false;
    for (const auto *finding : {&lifecycle, &relocation, &display, &automation, &polling}) {
        if (finding->lines.empty()) continue;
        any = true;
        out << "\n" << finding->title << " (lines ";
        for (size_t i = 0; i < std::min<size_t>(20, finding->lines.size()); ++i) {
            if (i) out << ", ";
            out << finding->lines[i];
        }
        if (finding->lines.size() > 20) out << ", ...";
        out << ")\n" << finding->advice << "\n";
    }
    if (!any) out << "\nNo listed script patterns found. This is not a physics or gameplay pass.\n";
    out << "\nPHYSICAL AND MAPPING CHECKS\n"
           "Inventory the saved Ball objects, trough geometry and actual sensor occupancy. "
           "Inspect both Collidable and Toy on visible guide primitives. "
           "Corroborate switch, output and insert IDs against the manual and profile; "
           "record inferred mappings separately.\n\n"
           "Use the Gadget source repository's tools/vpx developer commands for geometry inventories, mapping ledgers, "
           "layer organization, trough templates and guarded VPX writes. "
           "This inspection reads the active script only; it cannot validate those physical details.\n";
    return out.str();
}

InspectionResult inspectTable(const std::filesystem::path &applicationDir,
                              const std::filesystem::path &dataRoot,
                              const std::filesystem::path &tableFile,
                              const std::atomic<bool> &cancelled) {
    if (cancelled.load()) return {};
    try {
        std::string script;
        std::wstring error;
        if (!kiki::native::table_script::read(applicationDir, dataRoot, tableFile, &script, &error, &cancelled))
            return {{}, kiki::native::utf8(error)};
        if (cancelled.load()) return {};
        const auto overridePath = kiki::native::table_script::localOverride(tableFile);
        const auto profile = kiki::native::table_script::profileFromScript(script);
        auto ini = tableFile; ini.replace_extension(L".ini");
        std::ostringstream out;
        out << "TABLE AUTHORING INSPECTION\n\nTable: " << kiki::native::utf8(tableFile.wstring())
            << "\nTable directory: " << kiki::native::utf8(tableFile.parent_path().wstring())
            << "\nActive script: " << (overridePath.empty() ? "embedded in VPX" : kiki::native::utf8(overridePath.wstring()))
            << "\nKiki profile: " << (profile.empty() ? "not resolved from literal/constant LoadKiki or ProfileId" : profile)
            << "\nTable INI: " << (std::filesystem::is_regular_file(ini) ? "present" : "absent")
            << "\n\nKeep playable VPX files at the table's normal resource-folder level. "
               "Extraction and work folders can be underneath it. "
               "The intended installation folder cannot be inferred from the script.\n\n"
            << reviewScript(script);
        return {out.str(), {}};
    } catch (const std::exception &error) {
        return {{}, std::string("Could not inspect this table: ") + error.what()};
    }
}

std::string authoringGuide() { return embeddedAuthoringGuide; }
}
