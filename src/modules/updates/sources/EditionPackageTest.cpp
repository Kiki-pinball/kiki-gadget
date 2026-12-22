// Which Shared Library file an edition that updates from a folder installs.
// Argument: a prefix to read the packages with instead of the example one.
#include "EditionPackage.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {
using namespace kiki::native::edition_package;

int failures = 0;
std::string prefix = "example-edition-";

void check(bool ok, const char *what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++failures;
}

std::wstring wide(const std::string &text) { return {text.begin(), text.end()}; }

File package(const std::string &id, const std::string &version, char fill = 'a') {
    return {wide(id), packageName(prefix, version), false, std::string(64, fill)};
}

File named(const std::string &id, const std::string &name, bool folder = false) {
    return {wide(id), wide(name), folder, std::string(64, 'f')};
}
}  // namespace

int main(int argc, char **argv) {
    if (argc > 2) return 2;
    if (argc == 2) prefix = argv[1];
    check(packageName("p-", "1.0.0-alpha1") == L"p-v1.0.0-alpha1-x64.zip", "package name");

    Package chosen;
    std::vector<File> upgrade{package("old", "1.0.0-alpha7"), package("previous", "1.0.0-alpha9.2"),
                              named("foreign", "other-v1.0.0-alpha9.4-x64.zip"),
                              named("partial", prefix + "v1.0.0-alpha9.4-x64.zip.part"),
                              package("update", "1.0.0-alpha9.3", 'd')};
    check(newest(upgrade, prefix, &chosen) == Choice::Found && chosen.id == L"update" &&
              chosen.version == "1.0.0-alpha9.3" && chosen.sha256 == std::string(64, 'd'),
          "a dotted update wins over earlier releases and ignores other editions and partial files");
    upgrade.push_back(package("duplicate", "1.0.0-alpha9.3", 'e'));
    check(newest(upgrade, prefix, &chosen) == Choice::Ambiguous &&
              exact(upgrade, prefix, "1.0.0-alpha9.3", &chosen) == Choice::Ambiguous,
          "duplicate newest version cannot be installed automatically or by exact version");

    check(newest({package("a1", "1.0.0-alpha1", 'b')}, prefix, &chosen) == Choice::Found && chosen.id == L"a1" &&
              chosen.version == "1.0.0-alpha1" && chosen.sha256 == std::string(64, 'b') &&
              chosen.name == packageName(prefix, "1.0.0-alpha1"),
          "one package");
    const std::vector<File> several{package("p1", "1.0.0-alpha2"), package("p2", "1.0.0"),
                                    package("p3", "1.0.0-alpha.10"), package("p4", "0.294")};
    check(newest(several, prefix, &chosen) == Choice::Found && chosen.id == L"p2", "newest version of several");
    check(newest({several.rbegin(), several.rend()}, prefix, &chosen) == Choice::Found && chosen.id == L"p2",
          "newest version in any order");
    check(newest({package("p1", "1.0.0-alpha.2"), package("p3", "1.0.0-alpha.10")}, prefix, &chosen) ==
              Choice::Found && chosen.id == L"p3",
          "numeric order inside a pre-release");

    // Everything that is not exactly a package of a release version is ignored.
    const std::vector<File> other{
        named("x1", prefix + "v2.0.0-x64.zip", true), named("x2", prefix + "v2.0.0-x64.zip.part"),
        named("x3", prefix + "2.0.0-x64.zip"), named("x4", prefix + "v2.0.0-arm64.zip"),
        named("x5", "other-v2.0.0-x64.zip"), named("x6", prefix + "v2.0.0+build-x64.zip"),
        named("x7", prefix + "v2.0.0-01-x64.zip"), named("x7a", prefix + "v99999.0.0-x64.zip"), named("x8", prefix + "vnext-x64.zip"),
        named("x9", prefix + "v-x64.zip"), named("x10", "x" + prefix + "v2.0.0-x64.zip"),
        named("x11", prefix + "v2.0.0/../x-x64.zip"), named("", prefix + "v3.0.0-x64.zip"),
        named("x12", "notes.txt"), named("x13", "manifest.json")};
    check(newest(other, prefix, &chosen) == Choice::None && chosen.id.empty(), "nothing but other files");
    // Only versions a release can have: the release tools' rule.
    for (const char *version : {"99999.0.0", "1", "01.0", "1.00", "1.0.0.0.0", "65536.0",
                                "1.0.0-aaaaaaaaaaaaaaaaaaaaaaaaaaa", "1.0.0-alpha..1", "1.0.0-"}) {
        check(!releaseVersion(version), "a version no release can have");
        check(newest({package("v1", version)}, prefix, &chosen) == Choice::None, "a package of such a version");
    }
    check(std::string("1.0.0-aaaaaaaaaaaaaaaaaaaaaaaaaaa").size() == 33, "the long version has 33 characters");
    for (const char *version : {"0.294", "1.0.0", "65535.0.0.65535", "1.0.0-alpha1", "1.0.0-alpha.10",
                                "1.0.0-aaaaaaaaaaaaaaaaaaaaaaaaaa"})
        check(releaseVersion(version), "a release version");
    auto mixed = other;
    mixed.push_back(package("p1", "1.0.0"));
    check(newest(mixed, prefix, &chosen) == Choice::Found && chosen.id == L"p1", "a package among other files");
    check(newest({}, prefix, &chosen) == Choice::None, "an empty folder");
    check(newest({package("p1", "1.0.0")}, "", &chosen) == Choice::None, "no prefix, no package");

    // Two files of the newest version stop the check; older duplicates do not matter.
    check(newest({package("p1", "1.0.0"), package("p2", "1.0.0", 'b')}, prefix, &chosen) == Choice::Ambiguous &&
              chosen.id.empty(),
          "the newest version twice");
    check(newest({package("p1", "1.0"), package("p2", "1.0.0", 'b')}, prefix, &chosen) == Choice::Ambiguous,
          "the same version written twice");
    check(newest({package("p1", "1.0.0"), package("p2", "1.0.0"), package("p3", "1.0.1")}, prefix, &chosen) ==
              Choice::Found && chosen.id == L"p3",
          "an older version twice");
    check(newest({package("p3", "1.0.1"), package("p1", "1.0.0"), package("p2", "1.0.0")}, prefix, &chosen) ==
              Choice::Found && chosen.id == L"p3",
          "an older version twice after the newest");

    // One exact version, whatever else the folder holds.
    const std::vector<File> versions{package("p1", "1.0.0"), package("p2", "1.0.1"), package("p3", "0.294"),
                                     named("x1", prefix + "v1.0.1-x64.zip", true)};
    check(exact(versions, prefix, "1.0.0", &chosen) == Choice::Found && chosen.id == L"p1" &&
              chosen.version == "1.0.0",
          "the exact version among newer and older ones");
    check(exact(versions, prefix, "1.0.2", &chosen) == Choice::None && chosen.id.empty(),
          "only other versions");
    check(exact({package("p1", "1.0.0"), package("p2", "1.0")}, prefix, "1.0.0", &chosen) == Choice::Found &&
              chosen.id == L"p1",
          "another spelling of the version is another file");
    check(exact({package("p1", "1.0.0"), package("p2", "1.0.0")}, prefix, "1.0.0", &chosen) == Choice::Ambiguous,
          "the exact version twice");
    check(exact(versions, prefix, "01.0.0", &chosen) == Choice::None && exact(versions, "", "1.0.0", &chosen) ==
              Choice::None,
          "no release version, no prefix");

    // A listing without a digest is still chosen; the caller refuses it.
    File bare = package("p1", "1.0.0");
    bare.sha256.clear();
    check(newest({bare}, prefix, &chosen) == Choice::Found && chosen.sha256.empty(), "no digest passed on");

    if (failures) return 1;
    std::printf("edition package ok\n");
    return 0;
}
