#include "Platform.h"
#include "PublicRelease.h"
#ifdef KIKI_KIT_UPDATES
#include "KitUpdate.h"
#include "Preferences.h"
#endif
#include "Staging.h"
#include "modules/vpx/setup/VpxSetupDetail.h"
#ifdef _WIN32
#include "Actions.h"
#include "PublisherKey.h"
#include "modules/vpx/setup/VpxPackageSource.h"
#include "modules/vpx/setup/VpxSetup.h"
#include "modules/updates/sources/WindowsApplication.h"
#endif

namespace kiki::lite {
using namespace native;

UpdateOffer localUpdate(const fs::path &source) {
    return {utf8(io::name(source)), [source](const fs::path &work, fs::path &root,
                                             Task &task, std::wstring &error) {
        root = work / "package";
        return platform::unpackSupport(source, root, task, error);
    }};
}

bool onlineUpdatesAvailable() {
#ifdef KIKI_LITE_PUBLIC_RELEASES
    return true;
#elif defined(_WIN32)
    return kDefaultUpdateFeed[0] != 0;
#else
    return false;
#endif
}

#ifdef _WIN32
static UpdateOffer signedOffer(const update::File &file) {
    using namespace vpx_package_source;
    UpdateOffer offer;
    offer.label = file.name;
    offer.stage = [file](const fs::path &work, fs::path &root, Task &job, std::wstring &why) {
        StagedPackage staged;
        const auto status = [&](const auto &text) { job.report(20, text); };
        if (!stageNewestWindowsPackage(work.wstring(), status, &staged, &why,
                                       Channel::Stable, &file, LITE_VERSION)) return false;
        root = staged.extractedRoot;
        return true;
    };
    return offer;
}

bool checkSetupPackage(UpdateOffer &offer, Task &task, std::wstring &error) {
    offer = {};
    if (task.cancelled) { error = strings::cancelled; return false; }
    using namespace vpx_package_source;
    update::File file;
    if (!discoverNewestWindowsPackage(&file, &error, Channel::Stable)) return false;
    offer = signedOffer(file);
    return true;
}

namespace actions {
bool prepareSupport(const Build &build, const Installation &host, Download &files,
                    Task &task, std::wstring &error) {
    if (!product::edition.publicUpdates || files.current || host.plugins.empty()) return true;
    std::error_code ec;
    if (!fs::exists(host.plugins / "kiki", ec) && !ec) return true;
    const auto target = windows_app::engineBuild(files.application);
    if (target.empty() || ec || windows_app::versionField(files.application, L"InternalName") != L"Kiki Gadget Lite" ||
        (!build.version.empty() && windows_app::versionField(files.application, L"ProductVersion") != wide(build.version))) {
        error = L"Could not verify the runtime required by the new Gadget application.";
        return false;
    }
    if (target == engine::buildId && !runtime_updates::needsMatchingRuntime(host.plugins / "kiki")) return true;
    update::File package;
    update::Contract contract;
    using namespace vpx_package_source;
    if (!task.report(91, wide(strings::runtimeChecking)) ||
        !discoverSignedPackage(runtime_updates::feedFor(kDefaultUpdateFeed, !build.releasePage.empty()),
                               contract, &package, &error, Channel::Stable) || task.cancelled) return false;
    if (wide(contract.releaseVersion) != windows_app::versionField(files.application, L"ProductVersion")) {
        error = L"Gadget and its matching VPX package are not available together yet. Check for updates again later.";
        return false;
    }
    StagedPackage staged;
    if (!stageNewestWindowsPackage(files.work.path().wstring(),
            [&](const auto &text) { task.report(95, text); }, &staged, &error, Channel::Stable,
            &package, wide(contract.releaseVersion), nullptr, {}, {}, {}, target) || task.cancelled) return false;
    files.supportHost = host.executable;
    files.supportRoot = staged.extractedRoot;
    files.supportReceipt = pipeline::hash(files.supportRoot / "kiki/SHA256SUMS");
    if (files.supportReceipt.empty()) { error = strings::badPackage; return false; }
    return true;
}

bool applyWithSupport(const Download &files, const Installation &host,
                      const std::function<bool(std::wstring &)> &restartApp, std::wstring &error) {
    if (files.supportRoot.empty()) return restartApp(error);
    const auto source = files.supportRoot / "kiki";
    if (!product::edition.publicUpdates || host.executable != files.supportHost ||
        host.plugins != files.supportHost.parent_path() / "plugins" ||
        files.supportReceipt.empty() || pipeline::hash(source / "SHA256SUMS") != files.supportReceipt ||
        !companion_files::pluginHasId(source / "plugin.cfg", "Kiki")) {
        error = strings::unsafeUpdate;
        return false;
    }
    Installation selected;
    if (!inspectHost(host.executable, selected, error) || selected.plugins != host.plugins) return false;
    std::wstring appError;
    const auto install = [&] {
        return vpxsetup::inspect(host.executable.wstring()).ready() && restartApp(appError);
    };
    if (vpxsetup::detail::publishPluginFiles(files.supportRoot, host.plugins / "kiki",
            io::name(files.work.path().filename()), install, &error)) return true;
    if (!appError.empty()) error = appError;
    return false;
}

RuntimeStatus compareRuntime(const fs::path &root, const update::Contract &contract, bool manual) {
    runtime_updates::Receipt installed;
    return runtime_updates::compare(root,contract,manual,LITE_VERSION,installed);
}

bool runtimeFeedConfigured() {
#ifdef KIKI_LITE_PUBLIC_RELEASES
    return true;
#else
    return kDefaultUpdateFeed[0] || pipeline::installedRun() || runtime_updates::hasPrivateFeed();
#endif
}

RuntimeCheck checkRuntime(const Installation &host, bool publicBuild, bool manual, Task &task) {
    if (!host.hasKiki || host.plugins.empty()) return {};
    RuntimeCheck result{RuntimeStatus::Unavailable,{}};
    if (task.cancelled || !runtimeFeedConfigured()) return result;
    const auto feed=runtime_updates::feedFor(kDefaultUpdateFeed,publicBuild);
    update::File file;
    update::Contract contract;
    std::wstring error;
    if (!vpx_package_source::discoverSignedPackage(feed,contract,&file,&error,vpx_package_source::Channel::Stable)
        || task.cancelled) return result;
    result.status=compareRuntime(host.plugins/"kiki",contract,manual);
    if (result.status==RuntimeStatus::Update) result.offer=signedOffer(file);
    return result;
}
} // namespace actions
#endif

bool checkForUpdates(UpdateOffer &offer, Task &task, std::wstring &error) {
    offer = {};
    if (task.cancelled) { error = strings::cancelled; return false; }
#ifdef KIKI_LITE_PUBLIC_RELEASES
#ifdef _WIN32
    if (!kDefaultUpdateFeed[0] && !pipeline::installedRun() && !runtime_updates::hasPrivateFeed())
#endif
        return latestPublicRelease(offer,task,error);
#endif
    if (!onlineUpdatesAvailable()) { error = strings::noFeed; return false; }
#ifdef _WIN32
    return checkSetupPackage(offer, task, error);
#else
    return false;
#endif
}

namespace {
bool ordinary(const fs::path &path, fs::file_type kind) {
    std::error_code ec;
    if (fs::symlink_status(path, ec).type() != kind || ec) return false;
#ifdef _WIN32
    const auto flags = GetFileAttributesW(path.c_str());
    return flags != INVALID_FILE_ATTRIBUTES && !(flags & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    return true;
#endif
}

// Only package-owned files are replaceable. Also check every directory on
// the path so a local link cannot redirect a write outside the plugin.
bool canUpdate(const fs::path &current, const fs::path &incoming, std::wstring &error) {
    std::set<std::string> managed;
    if (!ordinary(current, fs::file_type::directory) ||
        !ordinary(current / "SHA256SUMS", fs::file_type::regular) ||
        !ordinary(current / "plugin.cfg", fs::file_type::regular) ||
        !companion_files::pluginHasId(current / "plugin.cfg", "Kiki") ||
        !vpxsetup::detail::verifyPackageManifest(current, nullptr, false, &managed, true)) {
        error = strings::unsafeUpdate;
        return false;
    }
    managed.insert("SHA256SUMS");
    managed.insert("plugin.cfg");
    std::error_code ec;
    fs::recursive_directory_iterator it(incoming, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        const auto name = it->path().lexically_relative(incoming);
        const auto dest = current / name;
        const auto status = fs::symlink_status(dest, ec);
        if (status.type() == fs::file_type::not_found && ec == std::errc::no_such_file_or_directory) {
            ec.clear();
            continue;
        }
        if (ec) break;
        if (!fs::exists(status)) continue;
        if (it->is_directory() ? !ordinary(dest, fs::file_type::directory)
                               : !ordinary(dest, fs::file_type::regular) || !managed.contains(name.generic_string())) {
            error = strings::updateConflict + io::name(dest);
            return false;
        }
    }
    if (ec) { error = strings::unsafeUpdate; return false; }
    return true;
}
} // namespace

bool updateSupport(const UpdateOffer &offer, Installation &host, bool &changed,
                   Task &task, std::wstring &error) {
    changed = false;
    error.clear();
    Installation selected;
    if (!inspectHost(host.executable, selected, error)) return false;
    const auto destination = selected.plugins / "kiki";
    // The Windows Public publisher can prove ownership of a damaged folder
    // from the channel or receipt. Other editions keep their existing rules.
    bool repairable = false;
#ifdef _WIN32
    repairable = product::edition.publicUpdates && ordinary(destination, fs::file_type::directory);
#endif
    if ((!selected.hasKiki && !repairable) || !offer.stage || selected.plugins != host.plugins ||
        !ordinary(selected.plugins, fs::file_type::directory)) {
        error = strings::unsafeUpdate;
        return false;
    }
    if (task.cancelled) { error = strings::cancelled; return false; }
    Staging work;
    fs::path root;
    auto parent = selected.plugins;
#ifdef KIKI_KIT_UPDATES
    const bool paired = !offer.kitVersion.empty();
    const auto app = executablePath(); // /proc/self/exe follows the old image after a swap.
    if (paired) {
        parent = kit::folder();
        std::error_code ec;
        if (parent.empty() || fs::equivalent(parent,selected.plugins,ec) || ec ||
            !verifySupport(parent / "kiki",error)) {
            error = L"Keep the extracted Gadget kit together in a writable folder outside VPX plugins.";
            return false;
        }
    }
#endif
    if (!work.begin(parent, error) || !offer.stage(work.path(), root, task, error)) return false;
    if (!task.report(85, strings::verifyingPackage)) { error = strings::cancelled; return false; }
    if (!verifySupport(root / "kiki", error) ||
        (!repairable && !canUpdate(destination, root / "kiki", error))) return false;
    if (!task.report(95, strings::applyingUpdate)) { error = strings::cancelled; return false; }
    std::vector<std::wstring> files;
    const auto ready = [&] {
        if (!platform::hasKiki(selected) ||
            !vpxsetup::detail::verifyPackageManifest(destination, nullptr)) return false;
#ifdef KIKI_KIT_UPDATES
        if (paired) {
            if (task.cancelled) return false;
            bool restored = true;
            // The VPX publisher still holds the old plugin files here. Returning
            // false rolls them back as well if Lite cannot switch or restart.
            task.restarted = kit::activate(parent,root,[&] { return kit::restart(app); },restored);
            if (task.restarted || !restored) work.retain();
            return task.restarted;
        }
#endif
        return true;
    };
    if (!vpxsetup::detail::publishPluginFiles(root, destination, io::name(work.path().filename()),
                                             ready, &error, &files)) {
#ifdef KIKI_KIT_UPDATES
        if (paired && work.path().empty())
            error = L"Could not restore every Gadget file. Recovery files were kept in " + io::name(root);
#endif
        return false;
    }
    host.hasKiki = true;
    changed = !files.empty();
    task.report(100, wide(changed ? strings::updated : strings::unchanged));
    return true;
}
} // namespace kiki::lite
