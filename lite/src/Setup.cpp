#include "Platform.h"
#ifdef _WIN32
#include "Actions.h"
#endif
#include "Strings.h"
#include "Staging.h"

#include "modules/vpx/setup/VpxRelease.h"
#include "modules/vpx/setup/VpxSetupDetail.h"

namespace kiki::lite {
namespace vpx = native::visual_pinball_update;

std::wstring hostFolderName() {
#ifdef __APPLE__
    return L"VPinballX_BGFX.app";
#else
    return L"VPinballX-" + vpx::kRelease;
#endif
}

bool inspectHost(const fs::path &selected, Installation &host, std::wstring &error) {
    error.clear();
    Installation found;
    std::error_code ec;
    auto app = selected;
#ifdef __APPLE__
    if (app.parent_path().filename() == "MacOS") app = app.parent_path().parent_path().parent_path();
    found.executable = app / "Contents" / "MacOS" / "VPinballX_BGFX";
    found.plugins = app / "Contents" / "PlugIns";
    found.tables = app.parent_path() / "Tables";
    const auto scripts = app / "Contents" / "Resources" / "scripts";
#else
    if (fs::is_regular_file(app, ec)) {
        found.executable = app;
        app = app.parent_path();
    } else {
#ifdef _WIN32
        found.executable = app / "VPinballX_BGFX64.exe";
#else
        found.executable = app / "VPinballX_BGFX";
#endif
    }
    found.plugins = app / "plugins";
    found.tables = app / "Tables";
    const auto scripts = app / "scripts";
#endif
    if (!found.executable.is_absolute() || !fs::is_regular_file(found.executable, ec)) {
        error = hostSelectionHint();
        return false;
    }
    const auto version = platform::version(found.executable);
    if (!vpx::isSupportedVersion(version)) {
        error = strings::invalidVpx;
        return false;
    }
    if (!fs::is_directory(found.plugins, ec) || !fs::is_regular_file(scripts / "core.vbs", ec) ||
        !fs::is_regular_file(scripts / "VPMKeys.vbs", ec)) {
        error = strings::incompleteVpx;
        return false;
    }
    for (auto part : version) {
        if (!found.version.empty()) found.version += L".";
        found.version += std::to_wstring(part);
    }
    found.layout = native::companion_files::layoutFormatForPlugins(found.plugins);
    found.hasKiki = platform::hasKiki(found);
    host = std::move(found);
    return true;
}

bool installHost(const fs::path &parent, Installation &host, Task &task, std::wstring &error,
                 HostSource source) {
    task.offerPinnedHost = false;
    error.clear();
    const auto destination = parent / io::path(hostFolderName());
    Staging stage;
    if (!unused(destination, error) || !stage.begin(parent, error)) return false;
    const auto staged = stage.path() / destination.filename();
    auto expected = vpx::kRelease + L"." + vpx::kRevision;
#ifdef _WIN32
    const bool unpacked = source == HostSource::Latest
        ? actions::stageLatestVpx(stage.path(),staged,expected,task,error)
        : platform::unpackHost(stage.path(),staged,task,error);
#else
    (void)source;
    const bool unpacked = platform::unpackHost(stage.path(),staged,task,error);
#endif
    if (!unpacked) return false;
    task.report(95, strings::checkingVpx);
    Installation checked;
    if (!inspectHost(staged, checked, error)) return false;
    if (checked.version != expected) {
        error = strings::unexpectedVpx;
        return false;
    }
    if (!publish(staged, destination, task, error)) return false;
    if (!inspectHost(destination, host, error)) return false;
    task.report(100, strings::vpxInstalled);
    return true;
}

bool verifySupport(const fs::path &plugin, std::wstring &error) {
    std::vector<std::wstring> problems;
    if (!native::vpxsetup::detail::verifyPackageManifest(plugin, &problems, true)) {
        error = problems.empty() ? strings::badPackage : problems.front();
        return false;
    }
    if (!native::companion_files::pluginHasId(plugin / "plugin.cfg", "Kiki")) {
        error = strings::badPlugin;
        return false;
    }
#ifdef _WIN32
    if (native::runtime_updates::needsMatchingRuntime(plugin)) {
        error = L"This package belongs to another Gadget release. Choose the matching package or update Gadget first.";
        return false;
    }
#endif
    return true;
}

static bool installNew(const UpdateOffer &source, Installation &host, Task &task, std::wstring &error) {
    error.clear();
    if (task.cancelled) { error = strings::cancelled; return false; }
    Installation selected;
    if (!inspectHost(host.executable, selected, error)) return false;
    const auto destination = selected.plugins / "kiki";
    Staging stage;
    if (!unused(destination, error) || !stage.begin(selected.plugins, error)) return false;
    fs::path unpacked;
    if (!source.stage(stage.path(), unpacked, task, error)) return false;
    task.report(85, strings::verifyingPackage);
    const auto plugin = unpacked / "kiki";
    if (!verifySupport(plugin, error)) return false;
    if (!publish(plugin, destination, task, error)) return false;
    host.hasKiki = platform::hasKiki(selected);
    if (!host.hasKiki) {
        error = strings::checkFiles + io::name(destination);
        return false;
    }
    task.report(100, strings::pluginInstalled);
    return true;
}

bool installSupport(const fs::path &source, Installation &host, Task &task, std::wstring &error) {
    return installNew(localUpdate(source), host, task, error);
}

#ifdef _WIN32
bool installOnlineSupport(Installation &host, Task &task, std::wstring &error) {
    // Check the destination before going online. A new installation must
    // never use the replacement path, even if a folder appears in the meantime.
    return installNew({{}, [](const fs::path &work, fs::path &root, Task &job, std::wstring &why) {
        UpdateOffer offer;
        job.report(5, native::wide(strings::checkingUpdates));
        if (!checkSetupPackage(offer, job, why)) return false;
        if (job.cancelled) { why = strings::cancelled; return false; }
        return offer.stage(work, root, job, why);
    }}, host, task, error);
}
#endif

bool installBundledSupport(Installation &host, Task &task, std::wstring &error) {
    return installNew({{}, [](const fs::path &work, fs::path &root, Task &job, std::wstring &why) {
        root = work / "package";
        return unpackBundle(root, job, why);
    }}, host, task, error);
}

bool downloadCard(const Image &image, const fs::path &file, Task &task, std::wstring &error) {
    using namespace native;
    std::error_code ec;
    const auto space = fs::space(file.parent_path(), ec);
    if (!stern_download::enoughFreeSpace(image.bytes, {!ec, space.available})) {
        error = strings::diskSpace;
        return false;
    }
    return platform::transferCard(image, file, task, error);
}
} // namespace kiki::lite
