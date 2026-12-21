#pragma once

#include <set>
#include <string>
#include <vector>

namespace kiki::native::game_discovery_detail {

std::wstring lower(std::wstring value);
std::wstring fileNameOf(const std::wstring &path);
std::wstring environment(const wchar_t *name);
std::wstring iniValue(const std::wstring &path, const wchar_t *key);
std::wstring projectValue(const std::wstring &path, const wchar_t *key);
std::vector<std::wstring> childDirectories(const std::wstring &root);
std::vector<std::wstring> iniFiles(const std::wstring &root);
std::vector<std::wstring> tableFiles(const std::wstring &root);
void appendUnique(std::vector<std::wstring> *paths,
                  std::set<std::wstring> *seen, const std::wstring &path);

}  // namespace kiki::native::game_discovery_detail
