#pragma once
#include <string>
#include <filesystem>
#include <atomic>

namespace kiki::native::table_script {
// profile holds only an unambiguous literal or constant, never evaluated VBScript.
// declared reports any LoadKiki or ProfileId statement outside comments and string
// literals, including dynamic, invalid or conflicting ones that leave profile empty.
struct ScriptProfile { std::string profile; bool declared = false; };
ScriptProfile scriptProfile(const std::string &script);
// Returns only an unambiguous literal or constant, never evaluates VBScript.
std::string profileFromScript(const std::string &script);
// VPX's local override precedence: table.vbs, then <folder>.vbs.
std::filesystem::path localOverride(const std::filesystem::path &table);
bool readLocalOverride(const std::filesystem::path &table, std::string *script,
                       std::wstring *error);
std::string profileFromLocalOverride(const std::filesystem::path &table);
std::wstring applyDif(const std::filesystem::path &application, const std::filesystem::path &data,
                      const std::filesystem::path &base, const std::filesystem::path &patch,
                      const std::filesystem::path &target, const std::atomic<bool> &cancel);
bool read(const std::filesystem::path &application, const std::filesystem::path &data,
           const std::filesystem::path &table, std::string *script, std::wstring *error,
           const std::atomic<bool> *cancelled = nullptr);
}
