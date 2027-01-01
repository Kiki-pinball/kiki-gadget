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
#include "BundledPackage.h"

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
                      L"In Gadget, open the library and use the gear menu > Installations > Install plugin from ZIP.";
        return false;
    }
    return selectSignedPackage(envelope, contract, package, error, channel);
}

bool hasBundledPackage(const std::wstring &configuredFeed) {
    return kiki::product::edition.publicUpdates &&
        runtime_updates::feedFor(configuredFeed.empty() ? kDefaultUpdateFeed : configuredFeed, false)
            == runtime_updates::publicFeed && bundled_package::current().size != 0;
}

std::wstring bundledRuntime(const std::wstring &cache, std::wstring *error) {
    if (cache.empty() || !kiki::product::edition.publicUpdates) return {};
    const auto &bundle = bundled_package::current();
    if (!bundle.size) return {};
    const auto root = fs::path(cache) / "bundled-runtime";
    const auto target = root / bundle.digest;
    const auto runtime = target / kiki::product::wideRuntime;
    std::error_code ec;
    const auto ready = [&] {
        return fs::is_regular_file(runtime, ec) && fs::is_regular_file(target / "libEGL.dll", ec) &&
               fs::is_regular_file(target / "libGLESv2.dll", ec);
    };
    if (ready()) return runtime.wstring();
    const auto stage = root / (L"stage-" + std::to_wstring(GetCurrentProcessId()) +
                               L"-" + std::to_wstring(GetTickCount64()));
    const auto zipFile = stage / "package.zip";
    const auto files = stage / "runtime";
    bool ok = fs::create_directories(files, ec) && bundle.copyTo(zipFile);
    for (const auto *name : {kiki::product::runtime, "libEGL.dll", "libGLESv2.dll"}) {
        if (ok) ok = zip::extractNamedMember(zipFile.wstring(), std::string("kiki/") + name,
                                             (files / name).wstring(), error);
    }
    if (ok) fs::rename(files, target, ec);
    zip::removeExtractedTree(stage.wstring());
    if (ready()) return runtime.wstring();
    if (error && error->empty()) *error = L"Could not prepare the included runtime in " + root.wstring();
    return {};
}

bool stageNewestWindowsPackage(const std::wstring &updateDirectory,
                               const Status &status,
                               StagedPackage *package,
                               std::wstring *error, Channel channel,
                               const update::File *offered, const std::wstring &gadgetVersion,
                               std::wstring *requiredGadgetVersion, const std::wstring &configuredFeed,
                               const update_progress::Notify &progress, const std::wstring &localZip,
                               std::string_view hostBuild, const std::wstring &bundledApp) {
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

    // A paired update may already have downloaded the exact package inside
    // the new executable. The signed offer still selects its size and digest.
    const auto embedded = !localZip.empty() || channel != Channel::Stable
        ? bundled_package::Package{}
        : !bundledApp.empty() ? bundled_package::read(bundledApp)
        : hasBundledPackage(configuredFeed) ? bundled_package::current() : bundled_package::Package{};
    const bool bundled = embedded.size && (!offered ||
        (embedded.digest == offered->sha256 && embedded.size == offered->size));
    update::File selected;
    bool ok = true;
    if (offered) selected = *offered;
    else if (localZip.empty() && !bundled) {
        report(status, L"Checking the signed VPX support package release...");
        ok = discoverNewestWindowsPackage(&selected, error, channel, nullptr, configuredFeed);
    }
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
    if (ok && (bundled || !localZip.empty())) {
        if (bundled) {
            if (!offered) package->selected.fileName = L"the included VPX plugin";
            ok = embedded.copyTo(archive);
        } else {
            if (!offered) package->selected.fileName = fs::path(localZip).filename().wstring();
            report(status, L"Reading the selected plugin ZIP...");
            ok = fs::file_size(localZip, failure) <= kMaximumPackageBytes && !failure &&
                 fs::copy_file(localZip, archive, fs::copy_options::none, failure);
        }
        if (ok && bundled && !offered) package->sha256 = embedded.digest;
        else if (ok) ok = update::sha256File(archive.wstring(), &package->sha256);
        if (ok && offered)
            ok = package->sha256 == offered->sha256 && fs::file_size(archive, failure) == offered->size && !failure;
        if (!ok) setError(error, offered ? L"The plugin ZIP does not match the signed update."
                                         : L"Could not read the VPX plugin ZIP.");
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
            if (!ok) setError(error, L"The VPX package does not match this Gadget build. "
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
