#pragma once

#include "InitialVpxPackage.h"
#include "VpxPackageChannel.h"
#include "core/SignedUpdateContract.h"
#include "modules/updates/download/UpdateProgress.h"

#include <cstdint>
#include <functional>
#include <string>

namespace kiki::native::vpx_package_source {

using Status = std::function<void(const std::wstring &)>;

struct StagedPackage {
    initial_vpx_package::Candidate selected;
    std::string sha256;
    std::wstring stagingDirectory;
    std::wstring extractedRoot;
};

bool hasBundledPackage(const std::wstring &configuredFeed);
std::wstring bundledRuntime(const std::wstring &cache, std::wstring *error);

// Read the package and its installed-file hashes from one verified envelope.
bool selectSignedPackage(const std::string &envelope, update::Contract &contract,
                         update::File *package, std::wstring *error, Channel channel);
bool discoverSignedPackage(const std::wstring &feed, update::Contract &contract,
                           update::File *package, std::wstring *error, Channel channel);

bool discoverNewestWindowsPackage(update::File *package,
                                   std::wstring *error = nullptr,
                                   Channel channel = Channel::Stable,
                                   std::wstring *minimumGadgetVersion = nullptr,
                                   const std::wstring &configuredFeed = {});

// offered, when supplied, must come from successful signed-feed discovery.
// It freezes the exact package accepted in the update confirmation.
bool stageNewestWindowsPackage(const std::wstring &updateDirectory,
                               const Status &status,
                               StagedPackage *package,
                               std::wstring *error = nullptr,
                               Channel channel = Channel::Stable,
                               const update::File *offered = nullptr,
                               const std::wstring &gadgetVersion = {},
                               std::wstring *requiredGadgetVersion = nullptr,
                               const std::wstring &configuredFeed = {},
                               const update_progress::Notify &progress = {},
                               const std::wstring &localZip = {},
                               std::string_view hostBuild = kiki::engine::buildId,
                               const std::wstring &bundledApp = {});

void discard(StagedPackage *package);

}  // namespace kiki::native::vpx_package_source
