#pragma once

#include "ImportPlan.h"

namespace kiki::native::importplan::detail {

std::wstring absolutePath(const std::wstring &path);
std::wstring resolvedPath(const std::wstring &path);
bool entryExists(const std::wstring &path);
bool parentIsDirectory(const std::wstring &path);
bool inside(const std::wstring &root, const std::wstring &candidate);
void add(Report *report, std::string code, std::string status,
         std::string message, std::wstring path = {});
std::string crc32(std::uint32_t value);
bool cacheMatches(const std::wstring &cache, const std::wstring &manifest,
                  const zip::ImageMember &identity);
void planArchiveSource(Report *report, const std::wstring &rawCache,
                       const std::string &imageMember, bool romSet);

}  // namespace kiki::native::importplan::detail
