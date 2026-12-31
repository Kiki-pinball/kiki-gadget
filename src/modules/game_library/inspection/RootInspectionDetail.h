#pragma once

#include "RootInspection.h"

#include <filesystem>
#include <string>
#include <vector>

namespace kiki::native::inspect::detail {

inline constexpr std::uint64_t kMaximumSidxBytes = 64ULL << 20;

std::wstring absolute(const std::wstring &path);
std::wstring lower(std::wstring value);
bool inside(const std::filesystem::path &root,
            const std::filesystem::path &candidate);
std::string relativePath(const std::filesystem::path &root,
                         const std::filesystem::path &path);
void issue(RootReport *report, std::string code, std::string message,
           std::string path = {});
void issue(SysrootReport *report, std::string code, std::string message,
           std::string path = {});
bool directoryInside(const std::filesystem::path &root,
                     const std::filesystem::path &path);
bool regularInside(const std::filesystem::path &root,
                   const std::filesystem::path &path);
bool reparsePoint(const std::filesystem::path &path);

struct GameCandidate {
    std::string title;
    std::filesystem::path path;
};

std::vector<GameCandidate> gameCandidates(const std::filesystem::path &root,
                                          RootReport *report, bool hashes);
void recognizeWrapper(const std::filesystem::path &root, RootReport *report);
void validateRuntimeLayout(const std::filesystem::path &root,
                           RootReport *report);
bool emptyIdentity(const Identity &value);
bool emptyRuntime(const Runtime &value);
RootReport inspectExtractedRoot(const std::wstring &path, InspectionDepth depth);
// A self-contained Spike 2 ROM set file (kind "rom_set"); see
// RootRomSetInspection.cpp.
RootReport inspectRomSetRoot(const std::wstring &path, InspectionDepth depth,
                             const std::string &compactSet = {});

}  // namespace kiki::native::inspect::detail
