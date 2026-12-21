#pragma once

#include "../archive/zip/Zip.h"

#include <string>
#include <vector>

namespace kiki::native::importplan {

struct Finding {
    std::string code;
    std::string status;
    std::string message;
    std::wstring path;
};

struct Issue {
    std::string code;
    std::string message;
    std::wstring path;
};

struct Report {
    std::string status = "blocked";
    bool ready = false;

    std::wstring sourcePath;
    std::wstring resolvedSource;
    std::string sourceKind;
    std::string platform;

    // Pre-extraction game identity, known only for a raw (non-ZIP) source
    // whose package index could be read before extraction.
    std::string gameId;
    std::string gameVersion;
    bool identityKnown = false;

    std::wstring destinationPath;
    std::wstring resolvedDestination;
    bool destinationExists = false;

    std::vector<zip::ImageMember> eligibleMembers;
    std::string requestedMember;
    std::string selectedMember;
    zip::ImageMember selectedIdentity;
    bool hasSelectedIdentity = false;

    std::wstring cachePath;
    std::wstring resolvedCache;
    std::wstring cacheManifestPath;
    std::wstring cachePartialPath;
    std::string cacheMode = "not_applicable";
    std::string cacheCreationAccess = "not_applicable";
    std::vector<std::wstring> cacheCollisions;

    std::wstring keyPath;
    std::wstring resolvedKey;
    bool keyProvided = false;
    bool keyFilePresent = false;
    int keyRequired = -1;  // -1 is JSON null.
    std::string keyStatus = "deferred";

    std::vector<Finding> prerequisites;
    std::vector<Issue> issues;
};

Report plan(const std::wstring &source, const std::wstring &destination,
            const std::wstring &rawCache = {},
            const std::string &imageMember = {},
            const std::wstring &keyPath = {});
// Plan into an existing ROM library. The verified identity determines the
// final ZIP name and publication separately checks that it is unused.
Report planRomSet(const std::wstring &source, const std::wstring &imagesDirectory,
                  const std::wstring &keyPath = {});
std::string toJson(const Report &report);
std::wstring toText(const Report &report);

}  // namespace kiki::native::importplan
