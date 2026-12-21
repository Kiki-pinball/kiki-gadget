#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace kiki::gadget_app {
// Check the effective INIs before moving files, including folder-named INIs.
// Each path returned here already selects the table-local folder being moved.
bool storageSidecars(const std::filesystem::path &table, const wchar_t *kind,
                     std::vector<std::wstring> *sidecars, std::wstring *error);
bool writeStorageSidecars(const std::vector<std::wstring> &sidecars, const wchar_t *kind,
                          const std::wstring &path, std::wstring *error);
void applyStorageToStarter(const std::filesystem::path &table, std::string *bytes);
}
