#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "PipelineUpdate.h"
#include "RuntimeUpdates.h"
#include "WindowsApplication.h"
#include "modules/vpx/setup/VpxPackageSource.h"
#include "modules/vpx/setup/VpxSetup.h"
#include "modules/vpx/setup/VpxSetupDetail.h"
#include "platform/ImportFile.h"

#include <fstream>

namespace kiki::native::pipeline {
namespace {
namespace source = vpx_package_source;

struct SupportStage {
    source::StagedPackage package;
    ~SupportStage() { source::discard(&package); }
};

// Both artifacts must belong to the same signed release. Recheck this
// offline in the helper as well, even when resuming a previous download.
bool stagePair(const update::UpdateJournal &journal, const std::string &envelope,
               const std::string &build, const std::wstring &localZip, SupportStage &stage,
               const update_progress::Notify &progress, std::wstring &error) {
    update::Contract contract;
    update::File package;
    if (!source::selectSignedPackage(envelope, contract, &package, &error, source::Channel::Stable))
        return false;
    const auto &app = journal.files.front();
    const std::wstring version(contract.releaseVersion.begin(), contract.releaseVersion.end());
    const auto signedApp = std::find_if(contract.components.begin(), contract.components.end(),
        [](const auto &component) { return component.id == "kiki-gadget"; });
    std::error_code ec;
    if (build.empty() || signedApp == contract.components.end() ||
        signedApp->file.sha256 != app.payloadSha256 || hash(app.source) != app.payloadSha256 ||
        fs::file_size(app.source, ec) != signedApp->file.size || ec ||
        windows_app::versionField(app.source, L"OriginalFilename") != product::edition.wideApplication ||
        windows_app::versionField(app.source, L"ProductVersion") != version ||
        (journal.paired() && package.sha256 != journal.supportSha256)) {
        error = L"Gadget and the VPX package must come from the same signed release. Check for updates again.";
        return false;
    }
    if (!source::stageNewestWindowsPackage(journal.pendingDirectory, {}, &stage.package, &error,
            source::Channel::Stable, &package, version, nullptr, {}, progress, localZip, build, app.source)) return false;
    if (stage.package.sha256 != package.sha256) {
        error = L"The VPX package changed while it was being prepared.";
        return false;
    }
    return true;
}
} // namespace

bool prepareSupport(update::UpdateJournal &journal, const std::wstring &vpx,
                    const std::string &envelope, bool requested,
                    const update_progress::Notify &progress, std::wstring &error) {
    if (!product::edition.publicUpdates) return true;
    if (journal.files.size() != 1 || journal.files.front().component != "kiki-gadget" || journal.paired()) {
        error = L"Cannot identify the staged Gadget application.";
        return false;
    }
    // Standalone Gadget works without VPX. Never create an installation as
    // a side effect of updating the app if the user has not selected one.
    if (vpx.empty() && !requested) return true;
    const fs::path host(vpx);
    const fs::path destination = host.parent_path() / L"plugins/kiki";
    std::error_code ec;
    if (!requested && !fs::exists(destination, ec) && !ec) return true;
    const auto build = windows_app::engineBuild(journal.files.front().source);
    if (!requested && build == engine::buildId && !runtime_updates::needsMatchingRuntime(destination)) return true;
    if (build.empty() || !host.is_absolute() || _wcsicmp(host.filename().c_str(), L"VPinballX_BGFX64.exe") ||
        !fs::is_regular_file(host, ec) || ec || envelope.empty()) {
        error = L"Could not verify a matching Gadget and VPX update. Check the selected VPX installation and try again.";
        return false;
    }
    SupportStage stage;
    if (!stagePair(journal, envelope, build, {}, stage, progress, error)) return false;
    const fs::path pending(journal.pendingDirectory);
    const auto archive = fs::path(stage.package.stagingDirectory) / L"kiki-vpx-plugin.zip";
    io::File feed;
    if (!feed.create((pending / update::supportEnvelope).wstring()) ||
        !feed.write(envelope.data(), envelope.size()) || !feed.flush() ||
        !update::sha256Bytes(envelope, &journal.feedSha256) ||
        !io::publishNew(archive, pending / update::supportArchive)) {
        error = L"Could not save the verified VPX update for restart.";
        return false;
    }
    journal.supportSha256 = stage.package.sha256;
    journal.vpxExecutable = vpx;
    return true;
}

bool GadgetUpdate::prepareSupport(const std::wstring &vpx, const std::string &envelope, bool requested,
                                  const update_progress::Notify &progress, std::wstring &error) {
    if (pipeline::prepareSupport(journal, vpx, envelope, requested, progress, error)) return true;
    // A failed pairing must never be committed as an app-only restart.
    journal = {};
    return false;
}

bool installPrepared(const update::UpdateJournal &journal, std::wstring &error) {
    error.clear();
    const auto installApp = [&] {
        return update::applyPreparedUpdate(journal.files, journal.backupDirectory, &error);
    };
    if (!journal.paired()) return installApp();
    const fs::path pending(journal.pendingDirectory);
    const fs::path host(journal.vpxExecutable);
    std::error_code ec;
    if (!fs::is_regular_file(host, ec) || ec ||
        !update::preparedUpdateApplies((pending / L"update.json").wstring(), journal.applicationExecutable, &error)) {
        if (error.empty()) error = L"Cannot find the VPX installation selected for this update.";
        return false;
    }
    std::ifstream input(pending / update::supportEnvelope, std::ios::binary);
    std::string envelope(128 * 1024 + 1, '\0');
    input.read(envelope.data(), static_cast<std::streamsize>(envelope.size()));
    if (!input.eof() || input.bad() || !input.gcount()) {
        error = L"Cannot read the saved signed release feed.";
        return false;
    }
    envelope.resize(static_cast<size_t>(input.gcount()));
    SupportStage stage;
    if (!stagePair(journal, envelope, windows_app::engineBuild(journal.files.front().source),
                   (pending / update::supportArchive).wstring(), stage, {}, error)) return false;
    // The publisher keeps the old plugin and runtime until its callback
    // commits the app. A locked app or failed move rolls back both halves.
    const auto destination = host.parent_path() / L"plugins/kiki";
    std::wstring packageError;
    const auto transaction = std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
    if (!vpxsetup::detail::publishPluginFiles(stage.package.extractedRoot, destination, transaction,
            [&] { return vpxsetup::inspect(journal.vpxExecutable).ready() && installApp(); }, &packageError)) {
        if (error.empty()) error = packageError;
        return false;
    }
    return true;
}
} // namespace kiki::native::pipeline
