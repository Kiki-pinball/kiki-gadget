// Which public release an installed Gadget accepts, and how it orders it
// against the running copy.
#include "PipelineBuild.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {
using namespace kiki::native;
using pipeline::Build;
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

std::string gadgetRelease(int id, const std::string &tag, bool draft = false, bool preview = false) {
    return release(id, tag, {asset(id * 10 + 1, tag, "kiki-gadget.exe", 'a')}, draft, preview);
}

bool read(const std::vector<std::string> &releases, Build &build) {
    std::string text = "[";
    for (size_t index = 0; index < releases.size(); ++index) text += (index ? "," : "") + releases[index];
    json::Value list;
    if (!json::parse(text + "]", &list)) {
        check(false, "test list parses");
        return false;
    }
    return pipeline::publicBuild(list, build);
}
}  // namespace

int main() {
    check(pipeline::publicAssetName() == "kiki-gadget.exe",
          "name of the Full executable");
    Build build;
    check(read({gadgetRelease(7, "v1.0.0-alpha1")}, build) && build.id == 7 &&
              build.version == "1.0.0-alpha1" && build.number == 0 && build.app.id == 71 &&
              build.app.sha == std::string(64, 'a') && build.app.bytes == 1000 &&
              build.app.url == L"https://github.com/Kiki-pinball/kiki/releases/download/v1.0.0-alpha1/"
                               L"kiki-gadget.exe" &&
              build.releasePage == "https://github.com/Kiki-pinball/kiki/releases/tag/v1.0.0-alpha1",
          "the Full executable of a release");
    // The newest version wins, wherever it stands in the list.
    for (const auto &order : {std::vector<std::string>{gadgetRelease(1, "v1.0.0-alpha2"), gadgetRelease(2, "v1.0.0"),
                                                       gadgetRelease(3, "v1.0.0-alpha.10"), gadgetRelease(4, "v0.294")},
                              std::vector<std::string>{gadgetRelease(4, "v0.294"), gadgetRelease(3, "v1.0.0-alpha.10"),
                                                       gadgetRelease(2, "v1.0.0"), gadgetRelease(1, "v1.0.0-alpha2")}})
        check(read(order, build) && build.id == 2 && build.version == "1.0.0",
              "newest version of several");
    check(read({gadgetRelease(1, "v1.0.0-alpha.2"), gadgetRelease(3, "v1.0.0-alpha.10")}, build) && build.id == 3,
          "numeric order inside a pre-release");
    // Without the dot the identifier is text: alpha10 sorts below alpha2.
    check(read({gadgetRelease(1, "v1.0.0-alpha2"), gadgetRelease(3, "v1.0.0-alpha10")}, build) && build.id == 1,
          "text order inside a pre-release");
    {
        check(read({gadgetRelease(8,"v1.0.0-alpha8"), gadgetRelease(7,"v1.0.0-alpha7")}, build) &&
              build.id == 8 && pipeline::standing(build, 0, "1.0.0-alpha7") == Standing::Newer,
              "upgrade from the first standalone Windows release");
        check(read({gadgetRelease(9,"v1.0.0-alpha9"), gadgetRelease(10,"v1.0.0-beta.1")}, build) &&
              build.id == 10 && pipeline::standing(build, 0, "1.0.0-alpha9") == Standing::Newer,
              "leave undotted alpha tags via a higher series");
        check(read({gadgetRelease(20,"v1.0.0-beta.10"), gadgetRelease(19,"v1.0.0-beta.9")}, build) &&
              build.id == 20 && pipeline::standing(build, 0, "1.0.0-beta.9") == Standing::Newer,
              "the dotted series crosses single digits");
    }

    // Drafts, GitHub pre-releases, other tags and plugin-only releases are passed over.
    check(!read({gadgetRelease(1, "v1.0.0", true), gadgetRelease(2, "v1.0.1", false, true)}, build) && !build.id,
          "no draft and no pre-release");
    check(!read({gadgetRelease(1, "1.0.0"), gadgetRelease(2, "nightly"), gadgetRelease(3, "v1.0.0+build"), gadgetRelease(4, "v"),
                 gadgetRelease(5, "v1.0.0-01")},
                build),
          "only a tag of v and a version");
    check(read({release(9, "v2.0.0", {asset(91, "v2.0.0", "kiki-vpx-plugin-windows-mingw-x64-aa-bb.zip", 'd')}),
                gadgetRelease(1, "v1.0.0")},
               build) && build.id == 1,
          "a plugin-only release is independent");
    const std::string tag = "v1.0.0";
    const auto full = asset(11, tag, "kiki-gadget.exe", 'a');
    check(!read({release(1, tag, {full, full})}, build), "duplicate Gadget executable");
    check(!read({release(1, tag, {asset(12, "v9", "kiki-gadget.exe", 'b')})}, build),
          "a download address outside the release");
    // A damaged application release stops the check: it never falls back to an older one.
    const auto damaged = release(2, "v1.0.1", {asset(21, "v1.0.1", "kiki-gadget.exe", 'a', "starter")});
    for (const auto &order : {std::vector<std::string>{gadgetRelease(1, "v1.0.0"), damaged},
                              std::vector<std::string>{damaged, gadgetRelease(1, "v1.0.0")},
                              std::vector<std::string>{damaged, gadgetRelease(1, "v1.0.1.0")}})
        check(!read(order, build) && !build.id, "no fallback past a damaged release");
    // A newer intact release replaces it.
    for (const auto &order : {std::vector<std::string>{gadgetRelease(3, "v1.0.2"), damaged, gadgetRelease(1, "v1.0.0")},
                              std::vector<std::string>{gadgetRelease(1, "v1.0.0"), damaged, gadgetRelease(3, "v1.0.2")}})
        check(read(order, build) && build.id == 3 && build.version == "1.0.2",
              "a newer release replaces a damaged one");
    json::Value object;
    check(json::parse("{}", &object) && !pipeline::publicBuild(object, build), "not a list");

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
