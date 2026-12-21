#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "VpxPackageSource.h"

#include "../../updates/download/Download.h"
#include "PublisherKey.h"
#include "modules/updates/availability/UpdateAvailability.h"
#include "modules/updates/sources/RuntimeUpdates.h"
#include "modules/updates/sources/FeedAccess.h"
#include "VpxSetup.h"
#include "VpxSetupDetail.h"
#include "../../game_import/archive/zip/Zip.h"
#include "../../../core/ProductEdition.h"

#include <windows.h>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>

namespace fs = std::filesystem;

namespace kiki::native::vpx_package_source {
namespace {

constexpr std::uint64_t kMaximumPackageBytes = 256ULL * 1024ULL * 1024ULL;
constexpr std::uint64_t kMaximumExpandedBytes = 128ULL * 1024ULL * 1024ULL;

void report(const Status &status, const std::wstring &message) {
    if (status) status(message);
}

void setError(std::wstring *error, const std::wstring &message) {
    if (error) *error = message;
}

}  // namespace

// An edition without public updates never downloads or stages a public package.
static bool publicPackagesUnavailable(std::wstring *error) {
    if (kiki::product::edition.publicUpdates) return false;
    setError(error, L"VPX support packages are unavailable in this edition. No files were changed.");
    return true;
}

bool discoverNewestWindowsPackage(update::File *package, std::wstring *error, Channel channel,
                                 std::wstring *minimumGadgetVersion, const std::wstring &configuredFeed) {
    if (publicPackagesUnavailable(error)) return false;
    update::Contract contract;
    const auto feed = runtime_updates::setupFeed(configuredFeed.empty() ? kDefaultUpdateFeed : configuredFeed);
    if (!discoverSignedPackage(feed,contract,package,error,channel)) return false;
    if (minimumGadgetVersion) *minimumGadgetVersion = package->minimumGadgetVersion;
    return true;
}

bool selectSignedPackage(const std::string &envelope, update::Contract &contract,
                         update::File *package, std::wstring *error, Channel channel) {
    if (!package || publicPackagesUnavailable(error)) return false;
    const std::vector<std::uint8_t> key(kEmbeddedPublisherPublicKey.begin(),
                                       kEmbeddedPublisherPublicKey.end());
    if (!update::verifySignedFeedContract(envelope, key, &contract, error))
        return false;
    const auto *selected = selectedPackage(contract, channel);
    if (!selected || selected->size > kMaximumPackageBytes) {
        setError(error, L"The signed release feed has no compatible " +
            std::wstring(channelName(channel)) + L" VPX support package. No files were changed.");
        return false;
    }
    *package = *selected;
    package->minimumGadgetVersion = std::wstring(contract.minimumGadgetVersion.begin(), contract.minimumGadgetVersion.end());
    if (error) error->clear();
    return true;
}

bool discoverSignedPackage(const std::wstring &feed, update::Contract &contract,
                           update::File *package, std::wstring *error, Channel channel) {
    if (!package) return false;
    *package = {};
    if (publicPackagesUnavailable(error)) return false;
    std::string envelope;
    if (!feed_access::download(feed, 128 * 1024, &envelope, error)) {
        if (error && feed == runtime_updates::publicFeed)
            *error += L"\r\n\r\nCould not reach the public Kiki release on GitHub. "
                      L"In Gadget Full, open the library and use the gear menu > Installations > Install plugin from ZIP.";
        return false;
    }
    return selectSignedPackage(envelope, contract, package, error, channel);
}

// The local path supplies bytes only. The same publisher signature and
// compatibility rules select the package for online and offline setup.
static bool localPackage(const fs::path &zip, update::File &selected, std::wstring *error, Channel channel) {
    std::ifstream input(zip.parent_path() / L"kiki-stable-feed.json", std::ios::binary);
    std::string envelope(128 * 1024 + 1, '\0');
    input.read(envelope.data(), static_cast<std::streamsize>(envelope.size()));
    if (!input.eof() || input.bad() || input.gcount() == 0) {
        setError(error, L"Save kiki-stable-feed.json beside the plugin ZIP from the same GitHub release, then try again.");
        return false;
    }
    envelope.resize(static_cast<size_t>(input.gcount()));
    update::Contract contract;
    return selectSignedPackage(envelope, contract, &selected, error, channel);
}

bool stageNewestWindowsPackage(const std::wstring &updateDirectory,
                               const Status &status,
                               StagedPackage *package,
                               std::wstring *error, Channel channel,
                               const update::File *offered, const std::wstring &gadgetVersion,
                               std::wstring *requiredGadgetVersion, const std::wstring &configuredFeed,
                               const update_progress::Notify &progress, const std::wstring &localZip,
                               std::string_view hostBuild) {
    if (!package || updateDirectory.empty()) {
        setError(error, L"The VPX package staging destination is missing.");
        return false;
    }
    *package = {};
    // Covers an offered package too, before any directory or download.
    if (publicPackagesUnavailable(error)) return false;
    const fs::path stage = fs::path(updateDirectory) /
        (L"vpx-package-" + std::to_wstring(GetCurrentProcessId()) + L"-" +
         std::to_wstring(GetTickCount64()));
    const fs::path archive = stage / L"kiki-vpx-plugin.zip";
    const fs::path extracted = stage / L"extracted";
    package->stagingDirectory = stage.wstring();
    package->extractedRoot = extracted.wstring();

    std::error_code failure;
    if (!fs::create_directories(stage, failure)) {
        setError(error, L"Cannot create the VPX package staging directory.");
        *package = {};
        return false;
    }

    report(status, L"Checking the signed VPX support package release...");
    update::File selected;
    bool ok = true;
    if (!localZip.empty()) ok = localPackage(localZip, selected, error, channel);
    else if (offered) selected = *offered;
    else ok = discoverNewestWindowsPackage(&selected, error, channel, nullptr, configuredFeed);
    if (ok && !gadgetVersion.empty() && update_availability::newerGadget(selected.minimumGadgetVersion, gadgetVersion)) {
        if (requiredGadgetVersion) *requiredGadgetVersion = selected.minimumGadgetVersion;
        setError(error, L"Update Gadget to " + selected.minimumGadgetVersion + L" or later before installing this plugin package. Your current installation has not been changed.");
        discard(package); return false;
    }
    if (ok) {
        package->selected.fileName = std::wstring(selected.name.begin(), selected.name.end());
        package->selected.downloadUrl = selected.url;
        package->sha256 = selected.sha256;
    }
    if (ok && !localZip.empty()) {
        report(status, L"Verifying the selected plugin ZIP...");
        std::string digest;
        ok = fs::file_size(localZip, failure) == selected.size && !failure &&
             fs::copy_file(localZip, archive, fs::copy_options::none, failure) &&
             fs::file_size(archive, failure) == selected.size && !failure &&
             update::sha256File(archive.wstring(), &digest) && digest == selected.sha256;
        if (!ok) setError(error, L"Could not copy or verify the ZIP. Choose the VPX plugin ZIP and "
                                 L"kiki-stable-feed.json from the same release.");
    } else if (ok) {
        report(status, L"Downloading the matched plugin and runtime package...");
        const auto received = [&](std::uint64_t n) {
            if (progress) progress({L"Downloading plugin and runtime",package->selected.fileName,n,selected.size});
            return true;
        };
        received(0);
        ok = downloadVerifiedFile(selected.url, archive.wstring(),
                                  selected.size, selected.sha256, error, received, [&] {
            if (progress) progress({L"Verifying plugin and runtime",package->selected.fileName});
        });
    }

    std::vector<zip::ArchiveMember> members;
    if (ok) {
        report(status, L"Validating the VPX support package layout...");
        ok = zip::inspectArchive(archive.wstring(), &members, error);
        if (ok && !vpxsetup::validateInitialArchive(members, error)) {
            const std::wstring detail = error ? *error : std::wstring();
            setError(error, package->selected.fileName +
                                L" is not compatible with this Gadget.\r\n\r\n" +
                                detail);
            ok = false;
        }
    }
    if (ok) {
        report(status, L"Staging the VPX support files...");
        zip::ArchiveResult extractedResult;
        ok = zip::extractWithMemberProgress(archive.wstring(), extracted.wstring(),
                                 kMaximumExpandedBytes, &extractedResult,
                                 error, {}, [&](const auto &file,auto bytes,auto total,auto files,auto count) {
            if (progress) progress({L"Unpacking plugin and runtime",file,bytes,total,files,count});
        });
    }
    if (ok) {
        std::vector<std::wstring> problems;
        if (progress) progress({L"Checking extracted plugin files",L"SHA256SUMS"});
        const auto root = extracted / L"kiki";
        ok = vpxsetup::detail::verifyPackageManifest(root, &problems, true, nullptr, false,
            [&](const auto &file,auto checked,auto total) {
                if(progress)progress({L"Verifying plugin and runtime",file,0,0,checked,total});
            });
        if (!ok) setError(error, problems.empty() ? L"The staged plugin package failed verification." : problems.front());
        if (ok) {
            if(progress)progress({L"Checking runtime version",L"runtime-source.json"});
            std::ifstream input(root / L"runtime-source.json", std::ios::binary);
            std::string digest;
            const auto size = fs::file_size(root / L"runtime-source.json", failure);
            ok = input && !failure && size <= 128 * 1024 &&
                update::sha256File((root / kiki::product::wideRuntime).wstring(), &digest) &&
                acceptsRuntimeSource(std::string(std::istreambuf_iterator<char>(input), {}), digest, hostBuild);
            if (!ok) setError(error, L"The signed VPX package does not match this Gadget build. "
                                     L"Update Gadget and VPX support together or choose a package from the matching release.");
        }
    }
    if (!ok) discard(package);
    else if (error) error->clear();
    return ok;
}

void discard(StagedPackage *package) {
    if (!package) return;
    if (!package->stagingDirectory.empty())
        zip::removeExtractedTree(package->stagingDirectory);
    *package = {};
}

}  // namespace kiki::native::vpx_package_source
