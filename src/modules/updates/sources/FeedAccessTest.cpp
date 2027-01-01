// An edition without public updates requests no update feed, whatever is saved
// in the settings. Built twice: KIKI_TEST_PUBLIC_UPDATES=0 checks that no request
// is made, =1 checks that the same calls do reach the download in an edition
// with public updates, so the first result is not vacuous. The manual update
// check (UpdateCheck.cpp) and the background check use the same gate.
#include "FeedAccess.h"
#include "RuntimeUpdates.h"
#include "PipelineBuild.h"
#include "modules/vpx/setup/VpxPackageSource.h"
#include "modules/vpx/setup/VpxSetup.h"
#include "modules/vpx/setup/VpxSetupDetail.h"
#include "modules/game_import/archive/zip/Zip.h"

#include <chrono>
#include <cstdio>
#include <fstream>
#include <filesystem>
#include <string>

namespace kiki::product {
const Edition edition{"test-plugin.dll", L"test-plugin.dll", L"\\Kiki\\FeedAccessTest",
                      L"Kiki.FeedAccessTest.UI", L"Kiki.FeedAccessTest.Activate", "test",
                      KIKI_TEST_PUBLIC_UPDATES != 0, "kiki-gadget.exe", L"kiki-gadget.exe",
                      nullptr, false};
}

namespace {
int requests = 0;
int lookups = 0;
std::string publishedVersion;
std::wstring availableUrl;
std::wstring requestedUrl;
int failures = 0;

void check(bool ok, const char *what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++failures;
}
}  // namespace

// Only explicitly provisioned test responses succeed.
namespace kiki::native {
bool downloadHttpsBytes(const std::wstring &url, std::uint64_t, std::string *body, std::wstring *error) {
    requestedUrl = url;
    ++requests;
    if (!availableUrl.empty() && url == availableUrl) {
        *body = "fixture";
        return true;
    }
    if (error) *error = L"offline test";
    return false;
}
bool downloadVerifiedFile(const std::wstring &, const std::wstring &, std::uint64_t, const std::string &,
                          std::wstring *error, const DownloadProgress &, const DownloadVerificationStarted &,
                          const std::vector<std::wstring> &, const DownloadResponseError &) {
    ++requests;
    if (error) *error = L"offline test";
    return false;
}
namespace pipeline {
bool hex(const std::string &s, size_t n) { return s.size()==n && s.find_first_not_of("0123456789abcdef")==s.npos; }
bool latestPublicBuild(Build &build, const std::atomic<bool> &) {
    ++lookups;
    build.version = publishedVersion;
    return !publishedVersion.empty();
}
std::string hash(const fs::path &path) { return std::string(64,fs::exists(path)?'a':'b'); }
uint64_t installedRun() { return 0; }
Standing standing(const Build &) { return Standing::Unknown; }
}  // namespace pipeline
namespace vpxsetup {
bool validateInitialArchive(const std::vector<zip::ArchiveMember> &, std::wstring *) { return false; }
namespace detail {
bool verifyPackageManifest(const std::filesystem::path &, std::vector<std::wstring> *, bool,
                           std::set<std::string> *, bool, const std::function<void(const std::wstring &, size_t, size_t)> &) {
    return false;
}
}  // namespace detail
}  // namespace vpxsetup
namespace zip {
bool extractNamedMember(const std::wstring &, const std::string &, const std::wstring &, std::wstring *) {
    return false;
}
bool inspectArchive(const std::wstring &, std::vector<ArchiveMember> *, std::wstring *error) {
    if (error) *error = L"invalid local archive";
    return false;
}
bool extractWithMemberProgress(const std::wstring &, const std::wstring &, std::uint64_t, ArchiveResult *,
                               std::wstring *, const ArchiveProgress &, const MemberStarted &) { return false; }
bool removeExtractedTree(const std::wstring &stage) {
    std::error_code ec;
    std::filesystem::remove_all(stage, ec);
    return !ec;
}
}  // namespace zip
}  // namespace kiki::native

int main() {
    using namespace kiki::native;
    const std::wstring saved = runtime_updates::publicFeed;
    const bool publicUpdates = KIKI_TEST_PUBLIC_UPDATES != 0;
    std::wstring error;

    std::string body;
    check(!feed_access::download(saved, 1024, &body, &error), "no feed in this test succeeds");
    check(requests == (publicUpdates ? 1 : 0), "manual update gate");
    check(feed_access::usable(saved).empty() != publicUpdates, "saved feed setting");
    check(runtime_updates::feedFor(saved, true).empty() != publicUpdates, "feed selection");
    check(runtime_updates::feedFor({}, false).empty() != publicUpdates, "no built-in public fallback");

    const std::wstring oldDefault = L"https://github.com/Kiki-pinball/Kiki/releases/latest/download/kiki-stable-feed.json";
    const std::wstring expected = publicUpdates ? saved : L"";
    check(feed_access::usable(oldDefault) == expected, "canonical saved GitHub default");
    check(runtime_updates::feedFor(oldDefault, true) == expected, "canonical runtime feed");
    check(runtime_updates::setupFeed(oldDefault) == expected, "canonical guided setup feed");
    requestedUrl.clear();
    check(!feed_access::download(oldDefault, 1024, &body, &error) && requestedUrl == expected,
          "only Public requests the canonical GitHub URL");
    for (const auto &custom : {oldDefault + L"#sha256=" + std::wstring(64, L'a'),
                               oldDefault + L"?channel=test", oldDefault + L".other"}) {
        check(!runtime_updates::isPublicFeed(custom), "custom source stays outside release pipeline");
        check(feed_access::usable(custom) == (publicUpdates ? custom : L""), "preserve custom source");
    }

    check(lookups == (publicUpdates ? 2 : 0), "only public defaults resolve the release");
    requests = lookups = 0;
    publishedVersion = "1.2.3";
    availableUrl = L"https://github.com/Kiki-pinball/kiki/releases/download/developer-files/kiki-stable-feed-v1.2.3.json";
    check(feed_access::download(oldDefault, 1024, &body, &error) == publicUpdates,
          "setup resolves versioned feed for saved default");
    check(lookups == (publicUpdates ? 1 : 0) && requests == lookups, "setup lookup and download");
    pipeline::Build selected;
    selected.version = "1.2.3";
    lookups = requests = 0;
    check(feed_access::download(saved, 1024, &body, &error, &selected) == publicUpdates,
          "reuse release from Gadget check");
    check(!lookups && requests == (publicUpdates ? 1 : 0), "no second release lookup");
    availableUrl = saved;
    requests = 0;
    check(feed_access::download(saved, 1024, &body, &error, &selected) == publicUpdates,
          "legacy feed fallback for old releases");
    check(!lookups && requests == (publicUpdates ? 2 : 0), "fallback on missing versioned feed");
    availableUrl = L"https://example.test/custom.json";
    requests = 0;
    check(feed_access::download(availableUrl, 1024, &body, &error) == publicUpdates && !lookups,
          "custom feed bypasses release discovery");
    availableUrl.clear();
    publishedVersion.clear();
    requests = 0;
    update::File package;
    check(!vpx_package_source::discoverNewestWindowsPackage(&package, &error, vpx_package_source::Channel::Stable,
                                                            nullptr, saved), "VPX setup with a saved feed");
    update::Contract contract;
    check(!vpx_package_source::discoverSignedPackage(saved, contract, &package, &error,
                                                     vpx_package_source::Channel::Stable), "VPX feed read");
    check(requests == (publicUpdates ? 2 : 0), "VPX setup requests");

    // A manual selection must never fall back to a network request, even
    // when the release metadata beside the archive is missing or invalid.
    namespace fs = std::filesystem;
    namespace source = vpx_package_source;
    const auto root = fs::temp_directory_path() / ("kiki-feed-test-" +
        std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    if (!fs::create_directory(root)) return 1;
    {
        const auto marker = root / "KIKI_CHANNEL";
        const auto info = root / "runtime-source.json";
        const auto dll = root / kiki::product::runtime;
        const auto otherId = std::string(64, kiki::engine::buildId[0] == '1' ? '2' : '1');
        const auto describe = [&](const std::string &id, bool preview) {
            std::ofstream(info) << "{\"runtime_abi\":" << KIKI_HOST_ABI << ",\"channel\":\"test\","
                "\"frontends\":\"" << kiki::product::frontends << "\",\"build_id\":\"" << id
                << "\",\"local_preview\":" << (preview ? "true" : "false")
                << ",\"files\":{\"" << kiki::product::runtime << "\":\"" << std::string(64, 'a') << "\"}}";
        };
        std::ofstream(marker) << "test\n";
        std::ofstream(dll) << "runtime";
        check(!runtime_updates::needsMatchingRuntime(root), "local use needs no release metadata");
        describe(otherId, false);
        check(runtime_updates::needsMatchingRuntime(root) == publicUpdates, "recognize an older Public pair on startup");
        std::ofstream(marker) << "another\n";
        check(!runtime_updates::needsMatchingRuntime(root), "do not offer to replace another edition");
        std::ofstream(marker) << "test\n";
        describe(otherId, true);
        check(!runtime_updates::needsMatchingRuntime(root), "keep development overrides");
        describe(kiki::engine::buildId, false);
        check(!runtime_updates::needsMatchingRuntime(root), "a matching Public pair needs no repair");
        describe(otherId, false);
        fs::remove(dll);
        check(!runtime_updates::needsMatchingRuntime(root), "stale metadata is not evidence of an installed build");
        fs::remove(info);
        fs::remove(marker);
    }
#ifdef KIKI_PREVIEW_UPDATES
    {
        using namespace runtime_updates;
        const auto plugin=kiki::product::edition.plugin;
        const auto runtime=kiki::product::runtime;
        const auto metadata="runtime-source.json";
        std::ofstream(root/metadata) << R"({"local_preview":true})";
        std::ofstream(root/plugin) << "plugin";
        std::ofstream(root/runtime) << "runtime";
        std::ofstream(root/"SHA256SUMS") << std::string(64,'a') << "  " << plugin << "\n"
            << std::string(64,'a') << "  " << runtime << "\n" << std::string(64,'a') << "  " << metadata << "\n";
        update::Contract contract;
        contract.releaseVersion=contract.minimumGadgetVersion="1.0.0";
        contract.vpxPackageFiles={{plugin,std::string(64,'c')},{runtime,std::string(64,'c')}};
        Receipt receipt;
        auto comparePair=[&](bool manual){return compare(root,contract,manual,L"1.0.0",receipt);};
        check(comparePair(true)==Status::LocalPreview && comparePair(false)==Status::LocalPreview,
              "do not downgrade a local pair to a different build of this release");
        contract.releaseVersion="1.0.0-alpha7";
        for (bool manual : {false,true})
            check(compare(root,contract,manual,L"1.0.0-alpha8",receipt)==Status::LocalPreview,
                  "do not replace a verified local preview with an older release");
        contract.releaseVersion="invalid";
        check(comparePair(true)==Status::Update,"a malformed version cannot qualify a preview");
        contract.releaseVersion="1.0.1";
        check(comparePair(true)==Status::Update,"a newer release is still offered");
        contract.releaseVersion="1.0.0";
        fs::remove(root/runtime);
        for (bool manual : {false,true})
            check(comparePair(manual)==Status::Update,"a missing runtime still needs attention");
        std::ofstream(root/runtime) << "runtime";
        fs::remove(root/plugin);
        for (bool manual : {false,true})
            check(comparePair(manual)==Status::Update,"a missing plugin still needs attention");
        fs::remove(root/runtime);
        fs::remove(root/metadata);
        fs::remove(root/"SHA256SUMS");
    }
#endif
    requests = 0;
    const auto archive = root / "plugin.zip";
    std::ofstream(archive) << "not a signed release";
    const auto reject = [&] {
        source::StagedPackage staged;
        error.clear();
        check(!source::stageNewestWindowsPackage(root.wstring(), {}, &staged, &error,
            source::Channel::Stable, nullptr, {}, nullptr, {}, {}, archive.wstring()), "reject local ZIP");
        check(!error.empty() && staged.extractedRoot.empty() && requests == 0, "no unverified install or download");
    };
    reject();
    check((error == L"invalid local archive") == publicUpdates, "a local ZIP needs no companion feed");
    std::ofstream(root / "kiki-stable-feed.json") << "{}";
    reject();
    check((error == L"invalid local archive") == publicUpdates, "a neighboring feed does not select local files");
    source::StagedPackage resumed;
    package.sha256 = std::string(64, '0');
    package.size = fs::file_size(archive);
    check(!source::stageNewestWindowsPackage(root.wstring(), {}, &resumed, &error, source::Channel::Stable,
          &package, {}, nullptr, {}, {}, archive.wstring()), "reject wrong ZIP on paired update");
    check(!requests && (!publicUpdates || error.find(L"signed update") != error.npos),
          "resumed updates must match the signed offer before extraction");
    check(fs::exists(archive), "preserve chosen ZIP");
    fs::remove_all(root);

    if (failures) return 1;
    std::printf("feed access ok (public updates %s, %d requests)\n", publicUpdates ? "on" : "off", requests);
    return 0;
}
