#pragma once
#include "PublicRelease.h"

namespace kiki::lite::kit {
#if defined(__APPLE__) && defined(__aarch64__)
inline constexpr char target[] = "macos-arm64";
#elif defined(__APPLE__) && defined(__x86_64__)
inline constexpr char target[] = "macos-x64";
#elif defined(__linux__) && defined(__x86_64__)
inline constexpr char target[] = "linux-x64";
#else
#error No Public Lite kit for this platform
#endif
std::string archiveName();
fs::path folder();
bool prepareOffer(const ReleaseAsset &asset, UpdateOffer &offer, std::wstring &error);
bool activate(const fs::path &current, const fs::path &incoming,
              const std::function<bool()> &restart, bool &restored);
bool restart(const fs::path &app);
} // namespace kiki::lite::kit
