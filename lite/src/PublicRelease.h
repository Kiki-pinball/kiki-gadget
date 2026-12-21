#pragma once
#include "Workflow.h"

namespace kiki::lite {
constexpr size_t metadataLimit = 2 * 1024 * 1024;
struct ReleaseAsset {
    std::string name, url, digest;
    uint64_t bytes = 0;
    std::string version{};
};
bool parseRelease(const std::string &body, ReleaseAsset &result);
bool latestPublicRelease(UpdateOffer &offer, Task &task, std::wstring &error);
#ifndef _WIN32
namespace platform {
bool publicMetadata(const char *url, std::string &data);
bool publicPackage(const ReleaseAsset &asset, const fs::path &path, Task &task, std::wstring &error);
}
#endif
} // namespace kiki::lite
