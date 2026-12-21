// Exercises the real release EXE, publisher, journal and installer in a
// disposable installation. No application or downloaded code is launched.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "PipelineUpdate.h"
#include "WindowsApplication.h"
#include "RuntimeUpdates.h"
#include "modules/updates/download/Download.h"
#include "modules/vpx/setup/VpxPackageSource.h"
#include "modules/vpx/setup/VpxSetup.h"
#include "modules/vpx/setup/VpxSetupDetail.h"
#include <fstream>
#include <iostream>

namespace fs = std::filesystem;
using namespace kiki::native;
namespace {
fs::path fixtureZip;
std::wstring error;
std::string read(const fs::path &path) {
    std::ifstream stream(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(stream), {}};
}
void write(const fs::path &path, const std::string &bytes) {
    std::ofstream(path, std::ios::binary) << bytes;
}
#define CHECK(condition) do { if (!(condition)) { \
    std::cerr << "Failed at line " << __LINE__ << ": " << #condition << "\n"; \
    std::wcerr << error << L"\n"; return 1; } } while (false)
}

// The optional signed rehearsal uses local release assets in place of
// network I/O. Signature verification and all publication checks stay on.
namespace kiki::native {
bool downloadHttpsBytes(const std::wstring &, std::uint64_t, std::string *, std::wstring *) { return false; }
bool downloadVerifiedFile(const std::wstring &, const std::wstring &path, std::uint64_t size,
                          const std::string &sha, std::wstring *, const DownloadProgress &,
                          const DownloadVerificationStarted &, const std::vector<std::wstring> &,
                          const DownloadResponseError &) {
    std::error_code ec;
    return !fixtureZip.empty() && fs::copy_file(fixtureZip, path, ec) &&
           fs::file_size(path, ec) == size && !ec && pipeline::hash(path) == sha;
}
}

int main(int argc, char **argv) {
    // With a previous release, exercise its real signed ZIP and executable.
    // With a second signed release fixture, rehearse both sides of a restart.
    CHECK(argc == 2 || argc == 4 || argc == 5 || argc == 6);
    const fs::path app = fs::absolute(argv[1]);
    CHECK(windows_app::engineBuild(app) == kiki::engine::buildId);
    const auto root = fs::temp_directory_path() / ("Kiki release test " +
        std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()));
    CHECK(fs::create_directory(root));
    struct Cleanup { fs::path path; ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); } } cleanup{root};
    const auto data = root / "KikiData";
    fs::create_directories(data / "updates");
    fs::create_directories(data / "backups");
    const auto canonical = root / "kiki-gadget.exe";
    const auto renamed = root / "kiki-gadget (1).exe";
    const auto other = root / "other.exe";
    const auto host = root / "VPX/VPinballX_BGFX64.exe";
    const auto plugin = host.parent_path() / "plugins/kiki";
    fs::create_directories(plugin);
    write(host, "VPX");
    write(canonical, "keep existing download");
    fs::copy_file(fs::absolute(argv[0]), other);
    fs::create_directory(root / "dir");
    if (argc >= 4) fs::copy_file(fs::absolute(argv[2]), renamed);
    else {
        fs::copy_file(app, renamed);
        std::ofstream(renamed, std::ios::app | std::ios::binary) << "previous";
    }
    const auto old = pipeline::hash(renamed), next = pipeline::hash(app);
    CHECK(!old.empty() && !next.empty() && old != next);
    CHECK(windows_app::applicationTarget(renamed));
    CHECK(!windows_app::applicationTarget(other));
    CHECK(!windows_app::applicationTarget(root / L"dir/../kiki-gadget (1).exe"));
    const auto file = root / "download";
    write(file, "new download");
    const auto digest = pipeline::hash(file);
    fs::path saved;
    CHECK(!pipeline::saveBuildCopy(file, canonical, old, saved, error) && fs::exists(file));
    CHECK(pipeline::saveBuildCopy(file, canonical, digest, saved, error));
    CHECK(saved == root / "kiki-gadget (2).exe" && pipeline::hash(saved) == digest);
    write(file, "new download");
    CHECK(pipeline::saveBuildCopy(file, canonical, digest, saved, error));
    CHECK(saved == root / "kiki-gadget (2).exe" && fs::exists(file));
    CHECK(read(canonical) == "keep existing download" && pipeline::hash(renamed) == old);
    {
        pipeline::GadgetUpdate declined;
        CHECK(!declined.stageExecutable(app, next, other, data, L"1", error));
        CHECK(!declined.stageExecutable(app, old, renamed, data, L"1", error));
        CHECK(declined.stageExecutable(app, next, renamed, data, L"1", error));
        CHECK(!declined.prepareSupport(host.wstring(), "bad signature", true, {}, error));
        std::wstring helper, plan;
        CHECK(!declined.commit(helper, plan, error) && !fs::exists(data / "updates/pending-1/update.json"));
    }
    CHECK(!fs::exists(data / "updates/pending-1") && pipeline::hash(renamed) == old);
    if (argc == 4 || argc == 5) {
        namespace source = vpx_package_source;
        const auto previous = fs::absolute(argv[3]);
        const auto feed = read(previous.parent_path() / update::supportEnvelope);
        update::Contract contract;
        update::File package;
        CHECK(source::selectSignedPackage(feed, contract, &package, &error, source::Channel::Stable));
        CHECK(contract.components.front().file.sha256 == old && package.sha256 == pipeline::hash(previous));
        source::StagedPackage staged;
        const auto stage = [&](std::string_view id) {
            return source::stageNewestWindowsPackage(root.wstring(), {}, &staged, &error,
                source::Channel::Stable, nullptr, windows_app::versionField(renamed, L"ProductVersion"),
                nullptr, {}, {}, previous.wstring(), id);
        };
        // Early releases have no host identity resource. Their signed
        // runtime-source.json supplies the identity for this fixture only.
        const auto sourceFile = root / "previous.json";
        CHECK(zip::extractNamedMember(previous.wstring(), "kiki/runtime-source.json", sourceFile.wstring(), &error));
        json::Value metadata;
        CHECK(json::parse(read(sourceFile), &metadata));
        const auto previousId = pipeline::field(metadata, "build_id");
        CHECK(pipeline::hex(previousId, 64));
        if (previousId != kiki::engine::buildId) CHECK(!stage(kiki::engine::buildId));
        CHECK(stage(previousId));
        CHECK(vpxsetup::publishInitialInstall(staged.extractedRoot, host.wstring(), L"previous", false, &error));
        CHECK(runtime_updates::needsMatchingRuntime(plugin) == (previousId != kiki::engine::buildId));
        source::discard(&staged);
    }
    write(plugin / "KIKI_CHANNEL", "public\n");
    write(plugin / "plugin.cfg", "player settings");
    const auto installed = plugin / kiki::product::runtime;
    if (argc == 6) {
        fs::copy(fs::absolute(argv[3]), plugin, fs::copy_options::recursive | fs::copy_options::overwrite_existing);
        CHECK(runtime_updates::needsMatchingRuntime(plugin));
        write(plugin / "plugin.cfg", "player settings");
    }
    const auto before = pipeline::hash(installed);
    pipeline::GadgetUpdate updateApp;
    CHECK(updateApp.stageExecutable(app, next, renamed, data, L"2", error));
    if (argc == 6) {
        fixtureZip = fs::absolute(argv[4]);
        // An earlier app-only upgrade left this runtime behind. A new
        // update must pair it even if the plugin row was not selected.
        CHECK(updateApp.prepareSupport(host.wstring(), read(fs::absolute(argv[5])), false, {}, error));
        CHECK(updateApp.paired());
    } else {
        CHECK(updateApp.prepareSupport({}, {}, false, {}, error));
        CHECK(!updateApp.paired());
    }
    std::wstring helper, plan;
    CHECK(updateApp.commit(helper, plan, error));
    CHECK(pipeline::hash(helper) == old);
    CHECK(update::preparedUpdateApplies(plan, renamed.wstring(), &error));
    CHECK(!update::preparedUpdateApplies(plan, other.wstring(), &error));
    update::UpdateJournal journal;
    CHECK(update::readUpdateJournal(plan, &journal, &error));
    CHECK(journal.paired() == (argc == 6) && journal.files.size() == 1);
    CHECK(journal.files[0].target == renamed && journal.files[0].name == canonical.filename());
    const fs::path pending(journal.pendingDirectory);
    if (journal.paired()) {
        const auto feed = pending / update::supportEnvelope;
        const auto bytes = read(feed);
        write(feed, bytes + " ");
        CHECK(!update::preparedUpdateApplies(plan, renamed.wstring(), &error));
        write(feed, bytes);
    }
    const auto payload = fs::path(journal.files.front().source);
    {
        // Exercise the paired journal without a network connection. A
        // matching journal digest can never replace the publisher signature.
        auto pair = journal;
        const auto folder = data / "updates/pending-3";
        CHECK(fs::create_directory(folder));
        const auto file = (folder / "update.json").wstring();
        pair.pendingDirectory = folder.wstring();
        pair.backupDirectory = (data / "backups/backup-3").wstring();
        pair.vpxExecutable = other.wstring();
        fs::copy_file(payload, folder / journal.files.front().name);
        write(folder / update::supportArchive, "fixture");
        write(folder / update::supportEnvelope, "{}");
        pair.supportSha256 = pipeline::hash(folder / update::supportArchive);
        pair.feedSha256 = pipeline::hash(folder / update::supportEnvelope);
        CHECK(!update::writeUpdateJournal(file, pair, &error) && !fs::exists(file));
        pair.vpxExecutable = host.wstring();
        CHECK(update::writeUpdateJournal(file, pair, &error));
        CHECK(update::readUpdateJournal(file, &pair, &error) && pair.paired());
        CHECK(update::preparedUpdateApplies(file, renamed.wstring(), &error));
        CHECK(!pipeline::installPrepared(pair, error) && !error.empty());
        CHECK(pipeline::hash(renamed) == old && pipeline::hash(installed) == before);
        write(folder / update::supportArchive, "changed");
        CHECK(!update::preparedUpdateApplies(file, renamed.wstring(), &error));
        write(folder / update::supportArchive, "fixture");
        write(folder / update::supportEnvelope, "{} ");
        CHECK(!update::preparedUpdateApplies(file, renamed.wstring(), &error));
    }
    const auto size = fs::file_size(payload);
    std::ofstream(payload, std::ios::app | std::ios::binary) << "tamper";
    CHECK(!update::preparedUpdateApplies(plan, renamed.wstring(), &error));
    fs::resize_file(payload, size);
    CHECK(update::preparedUpdateApplies(plan, renamed.wstring(), &error));
    HANDLE held = CreateFileW(renamed.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    CHECK(held != INVALID_HANDLE_VALUE);
    const auto changed = pipeline::installPrepared(journal, error);
    CloseHandle(held);
    CHECK(!changed && pipeline::hash(renamed) == old && pipeline::hash(installed) == before);
    CHECK(read(plugin / "plugin.cfg") == "player settings");
    CHECK(update::preparedUpdateApplies(plan, renamed.wstring(), &error));
    CHECK(update::recordPreparedUpdateAttempt(journal.pendingDirectory, &error));
    CHECK(pipeline::installPrepared(journal, error));
    CHECK(pipeline::hash(renamed) == next && read(canonical) == "keep existing download");
    if (argc == 5) {
        // The older client can only restart the app. Exercise the new
        // startup diagnosis and publisher with a real local preview kit.
        CHECK(runtime_updates::needsMatchingRuntime(plugin));
        const auto preview = fs::absolute(argv[4]);
        json::Value metadata;
        CHECK(json::parse(read(preview / "kiki/runtime-source.json"), &metadata));
        CHECK(metadata.find("local_preview") && metadata.find("local_preview")->boolean());
        CHECK(pipeline::field(metadata, "build_id") == windows_app::engineBuild(renamed));
        CHECK(vpxsetup::publishInitialInstall(preview.wstring(), host.wstring(), L"repair", false, &error));
        CHECK(pipeline::hash(installed) == pipeline::hash(preview / "kiki" / kiki::product::runtime));
        CHECK(pipeline::hash(plugin / kiki::product::edition.plugin) ==
              pipeline::hash(preview / "kiki" / kiki::product::edition.plugin));
        CHECK(!runtime_updates::needsMatchingRuntime(plugin) && vpxsetup::inspect(host.wstring()).ready());
        CHECK(vpxsetup::detail::verifyPackageManifest(plugin, nullptr, true));
        CHECK(read(plugin / "plugin.cfg") == "player settings");
        std::cout << "Previous release and local preview recovery verified\n";
    }
    if (journal.paired()) {
        CHECK(pipeline::hash(installed) != before && !runtime_updates::needsMatchingRuntime(plugin));
        CHECK(vpxsetup::detail::verifyPackageManifest(plugin, nullptr, true));
        CHECK(vpxsetup::inspect(host.wstring()).ready());
        CHECK(read(plugin / "plugin.cfg") == "player settings");
    }
    CHECK(update::cleanupCompletedUpdate(plan, renamed.wstring(), &error));
    CHECK(!fs::exists(pending) && !fs::exists(journal.backupDirectory));
    std::cout << "Release update verified. Paired restart: " << journal.paired() << "\n";
    return 0;
}
