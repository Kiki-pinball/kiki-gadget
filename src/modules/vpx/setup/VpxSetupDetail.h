#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace kiki::native::vpxsetup::detail {

bool equalFiles(const std::filesystem::path &left, const std::filesystem::path &right);

struct ManifestFile {
    std::string name;
    std::string digest;
};
using Inventory = std::map<std::string, ManifestFile>;
// Parsing an old receipt proves neither the existence nor the contents of
// its files. Installers can use it to recognize the surviving original files.
bool readManifest(const std::filesystem::path &pluginDirectory, Inventory &expected,
                  std::vector<std::wstring> *problems = nullptr);

bool verifyPackageManifest(const std::filesystem::path &pluginDirectory,
                           std::vector<std::wstring> *problems,
                           bool requireExactInventory = false,
                           std::set<std::string> *managedFiles = nullptr,
                           bool allowModifiedConfig = false,
                           const std::function<void(const std::wstring &,size_t,size_t)> &onFile = {});

struct PublishOptions {
    // Replaces the proof that a populated destination is an intact
    // installation of this channel, for a caller that resumes its own
    // interrupted publication and checks the folder itself.
    std::function<bool(const std::filesystem::path &destination)> acceptExisting;
    // Asked once, after the first changed file is compared and copied and
    // immediately before its first rename; false stops with nothing changed.
    std::function<bool()> beforeChange;
    // Set false when a rollback could not put every previous file back,
    // including the file whose installation failed.
    bool *restored = nullptr;
    // Where the publisher writes its own temporary files (the manifest for a
    // kept plugin.cfg, a migrated plugin.cfg) instead of the staging root.
    std::filesystem::path scratch;
};

// Caller supplies a private staging root containing kiki/ and a readiness
// check to run before discarding the rollback files.
bool publishPluginFiles(const std::filesystem::path &root,
                        const std::filesystem::path &destination,
                        const std::wstring &transactionId,
                        const std::function<bool()> &verifyInstalled,
                        std::wstring *error,
                        std::vector<std::wstring> *changedFiles = nullptr,
                        std::vector<std::wstring> *deferredCleanup = nullptr,
                        const PublishOptions &options = {});

}  // namespace kiki::native::vpxsetup::detail
