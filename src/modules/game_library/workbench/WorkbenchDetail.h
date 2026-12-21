#pragma once

#include "Workbench.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace kiki::native::workbench::detail {

void setError(std::wstring *error, const std::wstring &message);
std::wstring iniValue(const PortablePaths &paths, const wchar_t *key,
                      const std::wstring &fallback = {});
std::wstring sectionSegment(std::wstring_view value);
std::wstring placementSection(std::wstring_view scope,
                              std::wstring_view windowName);
int iniInteger(const PortablePaths &paths, const std::wstring &section,
               const wchar_t *key, int fallback);
bool writeSectionIni(const PortablePaths &paths, const std::wstring &section,
                     const wchar_t *key, const std::wstring &value,
                     std::wstring *error);
bool writeIni(const PortablePaths &paths, const wchar_t *key,
              const std::wstring &value, std::wstring *error);
std::wstring trim(std::wstring value);
std::wstring lower(std::wstring value);
std::wstring htmlText(std::string_view html);
bool versionAt(std::wstring_view text, std::size_t position,
               std::size_t *end, std::wstring *version);
std::wstring utcTimestamp();
std::wstring safeSegment(std::wstring value);
std::wstring displayName(std::wstring value);
std::wstring catalogKey(std::wstring value);
bool ensureDirectory(const std::wstring &path, std::wstring *error);
bool writeNewFile(const std::wstring &path, const std::string &bytes,
                  std::wstring *error);
bool isVpxCompoundFile(const std::wstring &path);
std::wstring uniqueBackupDirectory(const PortablePaths &paths,
                                   const std::wstring &operation);
std::wstring baseName(const std::wstring &path);
std::string quoted(const std::wstring &value);
bool writeSnapshotManifest(const Snapshot &snapshot,
                           std::wstring *error);

}  // namespace kiki::native::workbench::detail
