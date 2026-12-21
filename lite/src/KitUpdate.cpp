#include "KitUpdate.h"
#include "Platform.h"
#include "Preferences.h"
#include <string_view>
#include "Staging.h"
#include "core/ProductEdition.h"
#include "modules/updates/policy/ReleaseVersion.h"

#include <array>
#include <fstream>

namespace kiki::lite::kit {
namespace {
#ifdef __APPLE__
constexpr auto application = "kiki-gadget-lite.app";
constexpr auto documentation = "notices";
constexpr auto binary = "kiki-gadget-lite.app/Contents/MacOS/kiki-gadget-lite";
#else
constexpr auto application = "kiki-gadget-lite";
constexpr auto documentation = "docs";
constexpr auto binary = application;
#endif
std::string name() { return std::string("kiki-gadget-lite-") + target; }

bool regularTree(const fs::path &root) {
    std::error_code ec;
    if (!fs::is_directory(fs::symlink_status(root, ec))) return false;
    for (fs::recursive_directory_iterator i(root, ec), end; !ec && i != end; i.increment(ec)) {
        auto status = i->symlink_status(ec);
        if (ec || !(fs::is_directory(status) || fs::is_regular_file(status))) return false;
    }
    return !ec;
}

bool matches(const fs::path &root, const std::string &version) {
    std::string line;
    std::ifstream input(root / "BUILD.txt");
    return std::getline(input,line) && line == "Public " + version + " " + target;
}

bool stage(const ReleaseAsset &asset, const fs::path &work, fs::path &root,
           Task &task, std::wstring &error) {
    const auto archive = work / asset.name;
    if (!platform::publicPackage(asset, archive, task, error)) return false;
    if (!task.report(81, strings::unpackKiki)) { error = strings::cancelled; return false; }
    root = work / name();
    std::error_code ec;
    // macOS bsdtar reads both ZIP and tar. Linux kits are gzip tarballs.
    if (!platform::runTool({"/usr/bin/tar","--no-same-owner","-xf",archive.string(),"-C",work.string()}) ||
        !regularTree(root) || !matches(root,asset.version) ||
        !fs::is_regular_file(root / binary,ec) ||
#ifdef __APPLE__
        !platform::runTool({"/usr/bin/codesign","--verify","--strict","--deep",(root / application).string()}) ||
#endif
        !platform::runTool({(root / binary).string(),"--check-kit",asset.version,target})) {
        error = strings::badBundle;
        return false;
    }
    fs::remove(archive,ec);
    return verifySupport(root / "kiki",error);
}

// Each swap is atomic and stays on the application's filesystem. Never fall
// back to deleting an existing destination on filesystems without exchange.
bool exchangeFiles(const fs::path &a, const fs::path &b) {
#ifdef __APPLE__
    return renamex_np(a.c_str(),b.c_str(),RENAME_SWAP) == 0;
#else
    return syscall(SYS_renameat2,AT_FDCWD,a.c_str(),AT_FDCWD,b.c_str(),RENAME_EXCHANGE) == 0;
#endif
}
} // namespace

std::string archiveName() {
#ifdef __APPLE__
    return name() + ".zip";
#else
    return name() + ".tar.gz";
#endif
}

fs::path folder() {
    const auto exe = executablePath();
    auto root = exe.parent_path();
#ifdef __APPLE__
    root = root.parent_path().parent_path().parent_path();
#endif
    return root.is_absolute() && root / binary == exe ? root : fs::path{};
}

bool prepareOffer(const ReleaseAsset &asset, UpdateOffer &offer, std::wstring &error) {
    using namespace native::update_policy;
    offer = {};
    const auto order = compareReleaseVersions(std::string_view(asset.version),std::string_view(KIKI_KIT_VERSION));
    if (!product::edition.publicUpdates || asset.name != archiveName() || order == VersionOrder::Unknown) {
        error = strings::noRelease;
        return false;
    }
    offer.kitVersion = asset.version;
    if (order != VersionOrder::Higher) {
        offer.label = "No newer release available. Installed version " KIKI_KIT_VERSION;
        return true;
    }
    offer.label = "Update Gadget, the VPX plugin and runtime to " + asset.version + ".";
    offer.stage = [asset](const fs::path &work, fs::path &root, Task &task, std::wstring &why) {
        return stage(asset,work,root,task,why);
    };
    return true;
}

bool activate(const fs::path &current, const fs::path &incoming,
              const std::function<bool()> &restartApp, bool &restored) {
    restored = true;
    // Only the five shipped entries move. Settings, saves and user files
    // beside the app stay in place. Preflight all entries before changing any.
    constexpr std::array names{"README.txt",documentation,"kiki","BUILD.txt",application};
    std::array<fs::path,names.size()> from, to;
    std::error_code ec;
    for (size_t i=0; i<names.size(); ++i) {
        from[i] = incoming / names[i];
        to[i] = current / names[i];
        const auto type = fs::symlink_status(from[i],ec).type();
        if (ec || (type != fs::file_type::directory && type != fs::file_type::regular) ||
            fs::symlink_status(to[i],ec).type() != type || ec) return false;
    }
    if (!matches(current,KIKI_KIT_VERSION)) return false;
    size_t swapped = 0;
    while (swapped < names.size() && exchangeFiles(from[swapped],to[swapped])) ++swapped;
    if (swapped == names.size() && restartApp()) return true;
    while (swapped) {
        --swapped;
        if (!exchangeFiles(from[swapped],to[swapped])) restored = false;
    }
    return false;
}
} // namespace kiki::lite::kit
