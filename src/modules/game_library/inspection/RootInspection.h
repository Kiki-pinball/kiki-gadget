#pragma once

#include <string>
#include <vector>

namespace kiki::native::inspect {

struct Issue {
    std::string code;
    std::string severity = "error";
    std::string message;
    std::string path;
};

struct Identity {
    std::string gameId;
    std::string version;
    std::string versionSlug;
    std::string titleDirectory;
    std::string sidx;
};

struct Runtime {
    std::string platform;
    std::string guestAbi;
    std::string gameBinary;
    std::string gameSha256;
    std::string interpreter;
    std::string loader;
};

// Identity reads metadata and the executable header. Full also computes
// digests for diagnostics, checked bundles and conversion comparisons.
enum class InspectionDepth { Identity, Full };

struct RootReport {
    std::wstring path;
    std::string kind = "merged";
    std::string layoutStatus = "incomplete";
    std::wstring candidateRoot;
    Identity identity;
    Runtime runtime;
    std::vector<Issue> issues;
    // True when the game executable was digested: runtime.gameSha256 is set
    // and a sidx_game_checksum_mismatch finding was possible. An
    // Identity report can be "complete" without ever hashing the binary.
    bool digested = false;
    // The selected VPX installation owns the executable, outside this game.
    bool installedSystem = false;
    bool vpmu = false;
};

struct LibraryReport {
    std::wstring path;
    std::vector<RootReport> roots;
    std::string error;
};

struct SysrootReport {
    std::wstring path;
    std::string platform;
    std::string guestAbi;
    std::string interpreter;
    std::string detectedPlatform;
    bool structurallyCompatible = false;
    std::vector<Issue> issues;
};

RootReport inspectRoot(const std::wstring &path,
                       InspectionDepth depth = InspectionDepth::Identity);
// Keep private system package checks separate from local Stern identification.
RootReport inspectForImport(const std::wstring &path);
std::wstring importProblem(const RootReport &report);
LibraryReport inspectLibrary(const std::wstring &path, unsigned maximumDepth = 2);
SysrootReport inspectSysroot(const std::wstring &path,
                            const std::string &platform,
                            const std::string &guestAbi,
                            const std::string &interpreter);

std::string rootJson(const RootReport &report);
std::string libraryJson(const LibraryReport &report);
std::string sysrootJson(const SysrootReport &report);
std::wstring rootText(const RootReport &report);
std::wstring libraryText(const LibraryReport &report);
std::wstring sysrootText(const SysrootReport &report);

}  // namespace kiki::native::inspect
