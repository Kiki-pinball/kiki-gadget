#pragma once

#include "core/Json.h"
#include <atomic>
#include <filesystem>
#include <functional>

namespace kiki::native::pipeline {
namespace fs = std::filesystem;
inline constexpr char repo[] = "Kiki-pinball/kiki-gadget";
inline constexpr uint64_t limit = 256ULL << 20;
enum class Edition { Gadget, Lite };
struct Artifact {
    uint64_t id = 0, bytes = 0;
    std::string sha;
    std::wstring url;
};
struct Build {
    uint64_t id = 0, number = 0;
    // A public release carries its version and no number.
    std::string version;
    std::string revision;
    Artifact app, support;
    bool noRuns = false;
    std::string releasePage;
};

using Progress = std::function<void(uint64_t)>;
bool metadata(const char *source, const std::string &endpoint, const fs::path &file,
              json::Value &doc, const std::atomic<bool> &cancel);
std::string field(const json::Value &value, const char *key);
uint64_t number(const json::Value &value, const char *key);
bool hex(const std::string &value, size_t length);
bool artifact(const json::Value &doc, const std::string &name, Artifact &item, bool optional = false);
bool releases(const char *repository, json::Value &list, const std::atomic<bool> &cancel);
bool releaseArtifact(const json::Value &asset, const std::string &expectedUrl, Artifact &item);
std::string publicAssetName(Edition edition);
bool publicBuild(const json::Value &list, Edition edition, Build &build);
bool latestPublicBuild(Edition edition, Build &build, const std::atomic<bool> &cancel);
std::string hash(const fs::path &path);
bool parseManifest(const std::string &body, Edition edition, Build &build);
bool configured();
bool releaseChecksEnabled();
uint64_t installedRun();
std::string installedVersion();
// How a build compares with a running copy: a public release by its version,
// every other build by its number. Unknown when the two cannot be compared.
enum class Standing { Unknown, Older, Current, Newer };
Standing standing(const Build &build, uint64_t installedNumber, const std::string &installedVersion);
Standing standing(const Build &build);
// The version of a public release, "#" and the number of any other build.
std::string buildLabel(const Build &build);
bool validGadgetArchive(const fs::path &archive);
bool latest(Edition edition, Build &build, const fs::path &work, const std::atomic<bool> &cancel, bool useFeed=true);
bool download(const char *source, const Artifact &item, const fs::path &path,
              const std::atomic<bool> &cancel, const Progress &received = {},
              const std::function<void()> &verifying = {});
} // namespace kiki::native::pipeline
