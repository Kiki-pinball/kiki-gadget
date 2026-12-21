#pragma once

#include "../../game_import/archive/zip/Zip.h"

#include <string>
#include <vector>

namespace kiki::native::vpxsetup {

struct Readiness {
    std::wstring pluginDirectory;
    std::wstring controllerScript;
    bool plugin = false;
    bool runtime = false;
    bool egl = false;
    bool gles = false;
    bool controller = false;
    bool packageManifest = false;
    bool matchedPackage = false;
    std::vector<std::wstring> packageProblems;

    bool requiredFilesPresent() const {
        return plugin && runtime && egl && gles && controller;
    }

    bool ready() const {
        return requiredFilesPresent();
    }
};

Readiness inspect(const std::wstring &vpxExecutable);
// Presentation checks cache required-file presence while those files retain
// their revision. Neither readiness entry point hashes installed files.
// Installation verification is separate in detail::verifyPackageManifest.
Readiness inspectCached(const std::wstring &vpxExecutable);
std::wstring pluginDirectory(const std::wstring &vpxExecutable);

bool guidedSetupRequiresSupportInstallation(const Readiness &readiness);

bool validateInitialArchive(const std::vector<zip::ArchiveMember> &members,
                            std::wstring *error = nullptr);

bool publishInitialInstall(const std::wstring &extractedRoot,
                           const std::wstring &vpxExecutable,
                           const std::wstring &transactionId,
                           bool force,
                           std::wstring *error = nullptr,
                           std::vector<std::wstring> *changedFiles = nullptr,
                           std::vector<std::wstring> *deferredCleanup = nullptr);

bool installedPackageMatches(const std::wstring &extractedRoot,
                             const std::wstring &vpxExecutable);

// Retire only previously recorded, unchanged transaction files below this VPX.
void cleanDeferredFiles(const std::wstring &vpxExecutable, const std::wstring &config);

std::wstring packageProblemsMessage(const Readiness &readiness);

}  // namespace kiki::native::vpxsetup
