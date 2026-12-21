#pragma once
#include "DisplayLayout.h"
#include <string>
#include <vector>

namespace kiki::native::machine_defaults {
struct Entry { std::string section, key, value; };
struct Plan {
    std::string before, after, global;
    std::vector<std::string> changes;
};
bool parse(const std::string &, std::vector<Entry> *, std::wstring *error);
bool validatePreferences(const std::vector<Entry> &, std::wstring *error);
bool read(const std::wstring &path, std::string *, std::wstring *error, bool missingAllowed = true);
std::wstring profilePath(const std::wstring &dataRoot);
bool saveProfile(const std::wstring &dataRoot, const std::string &expected, const std::string &, std::wstring *error);
std::string captureViewSettings(const std::string &);
bool isViewPreference(const Entry &);
bool withoutViewPreferences(const std::string &, std::string *, std::wstring *error);
Plan preview(const std::string &table, const std::string &global, const std::vector<Entry> &);
bool apply(const std::wstring &tableIni, const std::wstring &globalIni, const Plan &, std::wstring *backup, std::wstring *error);
bool starter(const std::wstring &dataRoot, const std::wstring &globalIni, const std::wstring &machineType,
             bool automatic, std::string *, std::wstring *error,
             companion_files::LayoutFormat format = companion_files::LayoutFormat::ScoreView);
}
