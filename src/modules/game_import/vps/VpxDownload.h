#pragma once
#include "modules/launchpad/backglass/VpsDatabase.h"
#include <filesystem>
#include <string>
#include <vector>
namespace kiki::native::vps_import {
std::vector<size_t> searchGames(const backglass::Database &, const std::wstring &query);
std::wstring suggestedFolder(const backglass::VpsGame &);
std::wstring folderProblem(const std::wstring &);
// Detects the content format and offers only VPX members. No archive paths are materialized.
bool inspectDownload(const std::wstring &path, const std::wstring &serverName,
                     std::vector<std::string> *members, std::wstring *error);
bool stageTable(const std::wstring &source, const std::string &member,
                const std::wstring &staged, std::wstring *error);
bool isVpx(const std::wstring &path);
std::wstring memberFileName(const std::string &member);
} // namespace kiki::native::vps_import
