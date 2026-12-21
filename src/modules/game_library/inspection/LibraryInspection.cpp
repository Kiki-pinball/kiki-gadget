#include "RootInspectionDetail.h"
#include "../../game_import/images/CardSupport.h"

#include "modules/game_import/package/Package.h"
#include "../../../platform/windows/PortableEnvironment.h"

#include <algorithm>
#include <deque>
#include <set>

namespace fs = std::filesystem;

namespace kiki::native::inspect {

using namespace detail;

LibraryReport inspectLibrary(const std::wstring &selected,
                             unsigned maximumDepth) {
    LibraryReport report;
    report.path = absolute(selected);
    const fs::path base(report.path);
    std::error_code failure;
    if (!fs::is_directory(base, failure)) {
        report.error = "The selected library path is not a directory.";
        return report;
    }
    std::deque<std::pair<fs::path, unsigned>> queue{{base, 0}};
    std::set<std::wstring> seen;
    while (!queue.empty()) {
        const auto [candidate, depth] = queue.front();
        queue.pop_front();
        const std::wstring key = lower(absolute(candidate.wstring()));
        if (!inside(base, candidate) || !seen.insert(key).second) continue;
        RootReport root = inspectRoot(candidate.wstring());
        if (root.kind == "nested" && !root.candidateRoot.empty())
            queue.push_front({root.candidateRoot, depth + 1});
        else if (root.kind != "unrecognized") {
            report.roots.push_back(std::move(root));
            continue;
        }
        if (depth >= maximumDepth) continue;
        for (fs::directory_iterator item(candidate, failure), end;
             !failure && item != end; item.increment(failure)) {
            const std::wstring name = item->path().filename().wstring();
            if (!name.empty() && name.front() == L'.') continue;
            if (item->is_directory(failure) && !reparsePoint(item->path()))
                queue.push_back({item->path(), depth + 1});
        }
        if (failure && candidate == base)
            report.error = "The selected library path could not be inspected: " +
                           failure.message();
        failure.clear();
    }
    return report;
}

SysrootReport inspectSysroot(const std::wstring &selected,
                             const std::string &platform,
                             const std::string &guestAbi,
                             const std::string &interpreter) {
    SysrootReport report;
    report.path = absolute(selected);
    report.platform = platform;
    report.guestAbi = guestAbi;
    report.interpreter = interpreter;
    const std::string_view expected = card::extended(platform) ? card::additional.abi :
        (platform == "spike1" || platform == "spike2" ? "armhf" : "");
    if (expected.empty()) {
        issue(&report, "unsupported_platform",
              "The selected game has an unsupported platform.");
        return report;
    }
    if (guestAbi != expected) {
        issue(&report, "platform_abi_mismatch",
              "The selected game platform and guest ABI disagree.");
        return report;
    }
    const fs::path root(report.path);
    std::error_code failure;
    if (!fs::is_directory(root, failure)) {
        issue(&report, "missing_sysroot",
              "The selected Stern sysroot is not a directory.");
        return report;
    }
    const RootReport donor = inspectRoot(report.path);
    report.detectedPlatform = donor.runtime.platform;
    if (donor.layoutStatus != "complete")
        issue(&report, "selected_resource_not_ready",
              "The selected Stern sysroot inventory contains structural findings.");
    else if (report.detectedPlatform != platform)
        issue(&report, "wrong_platform",
              "The selected Stern sysroot does not match " + platform + ".");
    std::vector<std::string> required{"bin", "lib", "usr", "etc/init.d", "data"};
    if (card::supports(platform)) required.push_back("connectivity");
    for (const std::string &name : required) {
        const fs::path path = root / wide(name);
        if (fs::is_directory(path, failure) && !inside(root, path))
            issue(&report, "path_escapes_root",
                  "The required sysroot path resolves outside the selected root.", name);
        else if (!fs::is_directory(path, failure))
            issue(&report, "missing_required_path",
                  "The selected Stern sysroot is missing " + name + ".", name);
    }
    if (platform != "spike1" && interpreter.empty())
        issue(&report, "missing_interpreter",
              "The selected game does not identify its guest loader.");
    else if (!interpreter.empty()) {
        std::string normalized = interpreter;
        std::replace(normalized.begin(), normalized.end(), '\\', '/');
        while (!normalized.empty() && normalized.front() == '/') normalized.erase(normalized.begin());
        const fs::path rel = fs::path(wide(normalized)).lexically_normal();
        bool escape = rel.empty();
        for (const auto &part : rel) if (part == L"..") escape = true;
        const fs::path loader = root / rel;
        if (escape)
            issue(&report, "invalid_interpreter",
                  "The game executable declares a loader outside the sysroot.");
        else if (fs::is_regular_file(loader, failure) && !inside(root, loader))
            issue(&report, "path_escapes_root",
                  "The guest loader resolves outside the selected root.", normalized);
        else if (!fs::is_regular_file(loader, failure))
            issue(&report, "missing_interpreter",
                  "The selected Stern sysroot is missing the game loader.", normalized);
        else if (!package::elfLoaderMatches(loader.wstring(), guestAbi))
            issue(&report, "invalid_interpreter",
                  "The selected Stern sysroot game loader is not a compatible ELF file.",
                  normalized);
    }
    report.structurallyCompatible = report.issues.empty();
    return report;
}

}  // namespace kiki::native::inspect
