// Which public release an installed Gadget accepts, and how it orders it
// against the running copy.
#include "PipelineBuild.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {
using namespace kiki::native;
using pipeline::Build;
using pipeline::Edition;
using pipeline::Standing;

int failures = 0;

void check(bool ok, const char *what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++failures;
}

const std::string root = "https://github.com/Kiki-pinball/kiki/releases/download/";

std::string digest(char fill) { return "sha256:" + std::string(64, fill); }

std::string asset(int id, const std::string &tag, const std::string &name, char fill,
                  const std::string &state = "uploaded") {
    return "{\"id\":" + std::to_string(id) + ",\"name\":\"" + name + "\",\"size\":1000,\"state\":\"" + state +
           "\",\"digest\":\"" + digest(fill) + "\",\"browser_download_url\":\"" + root + tag + "/" + name + "\"}";
}

std::string release(int id, const std::string &tag, const std::vector<std::string> &assets,
                    bool draft = false, bool preview = false) {
    std::string text = "{\"id\":" + std::to_string(id) + ",\"tag_name\":\"" + tag + "\",\"draft\":" +
                       (draft ? "true" : "false") + ",\"prerelease\":" + (preview ? "true" : "false") +
                       ",\"assets\":[";
    for (size_t index = 0; index < assets.size(); ++index) text += (index ? "," : "") + assets[index];
    return text + "]}";
}

// Both editions of a tag, named as the release tools name them.
std::string pair(int id, const std::string &tag, bool draft = false, bool preview = false) {
    return release(id, tag,
                   {asset(id * 10 + 1, tag, "kiki-gadget.exe", 'a'),
                    asset(id * 10 + 2, tag, "kiki-gadget-lite.exe", 'b')},
                   draft, preview);
}

bool read(const std::vector<std::string> &releases, Edition edition, Build &build) {
    std::string text = "[";
    for (size_t index = 0; index < releases.size(); ++index) text += (index ? "," : "") + releases[index];
    json::Value list;
    if (!json::parse(text + "]", &list)) {
        check(false, "test list parses");
        return false;
    }
    return pipeline::publicBuild(list, edition, build);
}
}  // namespace

int main() {
    check(pipeline::publicAssetName(Edition::Gadget) == "kiki-gadget.exe",
          "name of the Full executable");
    check(pipeline::publicAssetName(Edition::Lite) == "kiki-gadget-lite.exe",
          "name of the Lite executable");

    Build build;
    check(read({pair(7, "v1.0.0-alpha1")}, Edition::Gadget, build) && build.id == 7 &&
              build.version == "1.0.0-alpha1" && build.number == 0 && build.app.id == 71 &&
              build.app.sha == std::string(64, 'a') && build.app.bytes == 1000 &&
              build.app.url == L"https://github.com/Kiki-pinball/kiki/releases/download/v1.0.0-alpha1/"
                               L"kiki-gadget.exe" &&
              build.releasePage == "https://github.com/Kiki-pinball/kiki/releases/tag/v1.0.0-alpha1",
          "the Full executable of a release");
    check(read({pair(7, "v1.0.0-alpha1")}, Edition::Lite, build) && build.app.id == 72 &&
              build.app.sha == std::string(64, 'b') &&
              build.app.url == L"https://github.com/Kiki-pinball/kiki/releases/download/v1.0.0-alpha1/"
                               L"kiki-gadget-lite.exe",
          "the Lite executable of a release");

    // The newest version wins, wherever it stands in the list.
    for (const auto &order : {std::vector<std::string>{pair(1, "v1.0.0-alpha2"), pair(2, "v1.0.0"),
                                                       pair(3, "v1.0.0-alpha.10"), pair(4, "v0.294")},
                              std::vector<std::string>{pair(4, "v0.294"), pair(3, "v1.0.0-alpha.10"),
                                                       pair(2, "v1.0.0"), pair(1, "v1.0.0-alpha2")}})
        check(read(order, Edition::Gadget, build) && build.id == 2 && build.version == "1.0.0",
              "newest version of several");
    check(read({pair(1, "v1.0.0-alpha.2"), pair(3, "v1.0.0-alpha.10")}, Edition::Gadget, build) && build.id == 3,
          "numeric order inside a pre-release");
    // Without the dot the identifier is text: alpha10 sorts below alpha2.
    check(read({pair(1, "v1.0.0-alpha2"), pair(3, "v1.0.0-alpha10")}, Edition::Gadget, build) && build.id == 1,
          "text order inside a pre-release");
    for (const auto edition : {Edition::Gadget, Edition::Lite}) {
        check(read({pair(8,"v1.0.0-alpha8"), pair(7,"v1.0.0-alpha7")}, edition, build) &&
              build.id == 8 && pipeline::standing(build, 0, "1.0.0-alpha7") == Standing::Newer,
              "upgrade from the first standalone Windows release");
        check(read({pair(9,"v1.0.0-alpha9"), pair(10,"v1.0.0-beta.1")}, edition, build) &&
              build.id == 10 && pipeline::standing(build, 0, "1.0.0-alpha9") == Standing::Newer,
              "leave undotted alpha tags via a higher series");
        check(read({pair(20,"v1.0.0-beta.10"), pair(19,"v1.0.0-beta.9")}, edition, build) &&
              build.id == 20 && pipeline::standing(build, 0, "1.0.0-beta.9") == Standing::Newer,
              "the dotted series crosses single digits");
    }

    // Drafts, GitHub pre-releases, other tags and plugin-only releases are passed over.
    check(!read({pair(1, "v1.0.0", true), pair(2, "v1.0.1", false, true)}, Edition::Gadget, build) && !build.id,
          "no draft and no pre-release");
    check(!read({pair(1, "1.0.0"), pair(2, "nightly"), pair(3, "v1.0.0+build"), pair(4, "v"),
                 pair(5, "v1.0.0-01")},
                Edition::Gadget, build),
          "only a tag of v and a version");
    check(read({release(9, "v2.0.0", {asset(91, "v2.0.0", "kiki-vpx-plugin-windows-mingw-x64-aa-bb.zip", 'd')}),
                pair(1, "v1.0.0")},
               Edition::Gadget, build) && build.id == 1,
          "a plugin-only release is independent");
    // The archives of another tag do not make a release an application release.
    check(read({release(9, "v2.0.0", {asset(91, "v2.0.0", "kiki-v1.0.0-x64.zip", 'a'),
                                      asset(92, "v2.0.0", "kiki-gadget-lite-v1.0.0-windows-x64.zip", 'b')}),
                pair(1, "v1.0.0")},
               Edition::Gadget, build) && build.id == 1,
          "archives named after another tag");
    check(!read({release(9, "v2.0.0", {asset(91, "v2.0.0", "Kiki-Gadget-Windows-x64-build-18.zip", 'a'),
                                       asset(92, "v2.0.0", "Kiki-Gadget-Lite-Windows-x64-build-18.zip", 'b')})},
                Edition::Gadget, build),
          "the retired numbered names");

    // Full stands alone. A legacy companion must still be distinct and intact.
    const std::string tag = "v1.0.0";
    const auto full = asset(11, tag, "kiki-gadget.exe", 'a');
    const auto lite = asset(12, tag, "kiki-gadget-lite.exe", 'b');
    const auto standalone = release(1, tag, {full});
    check(read({standalone}, Edition::Gadget, build) && build.app.id == 11, "standalone Full");
    check(!read({standalone}, Edition::Lite, build), "never offer Full to Lite");
    const auto next = release(2, "v1.0.1", {asset(21, "v1.0.1", "kiki-gadget.exe", 'c'),
                                          asset(22, "v1.0.1", "kiki-gadget-lite-macos-x64.zip", 'd')});
    for (const auto &order : {std::vector<std::string>{pair(1, tag), next},
                              std::vector<std::string>{next, pair(1, tag)}}) {
        check(read(order, Edition::Gadget, build) && build.app.id == 21 &&
              build.version == "1.0.1", "upgrade from paired to standalone Full");
        check(!read(order, Edition::Lite, build), "no Lite fallback after retirement");
    }
    check(!read({release(1, tag, {lite})}, Edition::Gadget, build), "Lite alone cannot update Full");
    check(!read({release(1, tag, {full, full})}, Edition::Gadget, build), "duplicate standalone Full");
    check(!read({release(1, tag, {full, asset(11, tag, "kiki-gadget-lite.exe", 'b')})},
                Edition::Gadget, build), "same asset ID for both editions");
    check(!read({release(1, tag, {lite})}, Edition::Lite, build), "Full missing");
    check(!read({release(1, tag, {full, lite, asset(13, tag, "kiki-gadget.exe", 'e')})}, Edition::Gadget, build),
          "an executable twice");
    check(!read({release(1, tag, {full, asset(12, tag, "kiki-gadget-lite.exe", 'a')})}, Edition::Gadget, build),
          "the same bytes for both editions");
    check(!read({release(1, tag, {full, asset(12, tag, "kiki-gadget-lite.exe", 'b', "starter")})},
                Edition::Gadget, build),
          "an unfinished upload");
    check(!read({release(1, tag, {full, asset(12, "v9", "kiki-gadget-lite.exe", 'b')})}, Edition::Gadget, build),
          "a download address outside the release");
    const auto old = release(4, "v1.0.0-alpha2", {
        asset(41, "v1.0.0-alpha2", "kiki-gadget.exe", 'a'),
        asset(42, "v1.0.0-alpha2", "kiki-v1.0.0-alpha2-x64.zip", 'a'),
        asset(43, "v1.0.0-alpha2", "kiki-lite-v1.0.0-alpha2-x64.zip", 'b')});
    check(!read({old}, Edition::Lite, build), "alpha2 is not a new-format release");
    check(read({old, pair(5, "v1.0.0-alpha3")}, Edition::Lite, build) && build.app.id == 52,
          "a new release works with alpha2 still listed");
    // A damaged application release stops the check: it never falls back to an older one.
    const auto damaged = release(2, "v1.0.1", {asset(21, "v1.0.1", "kiki-gadget.exe", 'a', "starter")});
    for (const auto &order : {std::vector<std::string>{pair(1, "v1.0.0"), damaged},
                              std::vector<std::string>{damaged, pair(1, "v1.0.0")},
                              std::vector<std::string>{damaged, pair(1, "v1.0.1.0")}})
        check(!read(order, Edition::Gadget, build) && !build.id, "no fallback past a damaged release");
    // A newer intact release replaces it.
    for (const auto &order : {std::vector<std::string>{pair(3, "v1.0.2"), damaged, pair(1, "v1.0.0")},
                              std::vector<std::string>{pair(1, "v1.0.0"), damaged, pair(3, "v1.0.2")}})
        check(read(order, Edition::Gadget, build) && build.id == 3 && build.version == "1.0.2",
              "a newer release replaces a damaged one");
    json::Value object;
    check(json::parse("{}", &object) && !pipeline::publicBuild(object, Edition::Gadget, build), "not a list");

    // A public release is ordered by version, whatever the build numbers are.
    Build offered;
    offered.id = 1;
    offered.version = "1.0.0-alpha2";
    check(pipeline::standing(offered, 500, "1.0.0-alpha1") == Standing::Newer, "newer pre-release");
    check(pipeline::standing(offered, 1, "1.0.0-alpha2") == Standing::Current, "same version");
    check(pipeline::standing(offered, 1, "1.0.0") == Standing::Older, "release above its pre-release");
    check(pipeline::standing(offered, 1, "0.294") == Standing::Newer, "above the two-number versions");
    check(pipeline::standing(offered, 1, "development") == Standing::Unknown, "unversioned running copy");
    check(pipeline::standing(offered, 1, "") == Standing::Unknown, "no running version");
    offered.version = "1.0";
    check(pipeline::standing(offered, 1, "1.0.0") == Standing::Current, "missing numbers count as zero");
    check(pipeline::buildLabel(offered) == "1.0", "label of a release");

    // Any other build is ordered by its number.
    Build numbered;
    numbered.id = 1;
    numbered.number = 20;
    check(pipeline::standing(numbered, 19, "1.0.0") == Standing::Newer, "higher number");
    check(pipeline::standing(numbered, 20, "1.0.0") == Standing::Current, "same number");
    check(pipeline::standing(numbered, 21, "1.0.0") == Standing::Older, "lower number");
    check(pipeline::buildLabel(numbered) == "#20", "label of a numbered build");
    numbered.number = 0;
    check(pipeline::standing(numbered, 0, "1.0.0") == Standing::Unknown, "no number and no version");
    check(pipeline::standing(Build{}, 1, "1.0.0") == Standing::Unknown, "no build");

    if (failures) return 1;
    std::printf("public gadget release ok\n");
    return 0;
}
