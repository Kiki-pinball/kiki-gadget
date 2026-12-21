#pragma once
#include "Download.h"

namespace kiki::native::rehearsal {
bool metadataUrl(const std::wstring &url);
bool metadata(const std::wstring &url, uint64_t limit, std::string &body, std::wstring *error);
bool assetUrl(const std::wstring &url);
bool asset(const std::wstring &url, const std::wstring &destination, uint64_t bytes,
           const std::string &sha, const DownloadProgress &progress, std::wstring *error);
}
