#include "Platform.h"
#include "PublicRelease.h"
#ifdef KIKI_KIT_UPDATES
#include "KitUpdate.h"
#include "Preferences.h"
#endif
#include "Staging.h"
#include "modules/vpx/setup/VpxSetupDetail.h"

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
#else
    return false;
#endif
}


bool checkForUpdates(UpdateOffer &offer, Task &task, std::wstring &error) {
    offer = {};
    if (task.cancelled) { error = strings::cancelled; return false; }
#ifdef KIKI_LITE_PUBLIC_RELEASES
        return latestPublicRelease(offer,task,error);
#endif
    if (!onlineUpdatesAvailable()) { error = strings::noFeed; return false; }
    return false;
}

namespace {
bool ordinary(const fs::path &path, fs::file_type kind) {
    std::error_code ec;
    if (fs::symlink_status(path, ec).type() != kind || ec) return false;
    return true;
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
    if (!selected.hasKiki || !offer.stage || selected.plugins != host.plugins ||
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
        !canUpdate(destination, root / "kiki", error)) return false;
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
