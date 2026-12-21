// Checks the edition linked into this test against the shared code that reads
// it. Arguments: reject=<channel> requires that channel's runtime to be
// refused, no-public-updates requires public releases to stay unavailable.
#include "core/ProductEdition.h"
#include "modules/runtime/loading/MachineLibraryNames.h"
#include "modules/vpx/setup/VpxPackageChannel.h"
#include "platform/windows/CentralDataRoot.h"

#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <string>

namespace {

using kiki::product::edition;
int failures = 0;

void check(bool ok, const char *what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++failures;
}

bool sameName(const char *narrow, const wchar_t *wide) {
    for (; *narrow && *wide; ++narrow, ++wide)
        if (static_cast<unsigned char>(*narrow) != *wide) return false;
    return !*narrow && !*wide;
}

const std::string digest(64, 'a');

std::string runtimeSource(const std::string &channel, const std::string &runtime) {
    return "{\"runtime_abi\":" + std::to_string(KIKI_HOST_ABI) +
        ",\"build_id\":\"" + kiki::engine::buildId + "\",\"channel\":\"" + channel +
        "\",\"frontends\":\"" + kiki::product::frontends + "\",\"files\":{\"" + runtime +
        "\":\"" + digest + "\"}}";
}

bool accepts(const std::string &channel, const std::string &runtime) {
    return kiki::native::vpx_package_source::acceptsRuntimeSource(runtimeSource(channel, runtime), digest);
}

}  // namespace

int main(int argc, char **argv) {
    namespace libraries = kiki::native::machine_libraries;
    check(sameName(edition.plugin, edition.widePlugin), "plugin names agree");
    check(sameName(kiki::product::runtime, kiki::product::wideRuntime), "runtime names agree");
    check(std::wcscmp(libraries::runtime, kiki::product::wideRuntime) == 0, "runtime library name");
    check(libraries::pluginPath(L"plugins").filename() == edition.widePlugin, "plugin library name");
    check(std::wcscmp(edition.instanceScope, edition.activation) != 0, "separate instance identifiers");
    check(edition.application && sameName(edition.application, edition.wideApplication), "application names agree");
    const std::string application = edition.application ? edition.application : "";
    check(application.size() > 4 && application.compare(application.size() - 4, 4, ".exe") == 0 &&
          application.find_first_of("/\\:") == std::string::npos, "application is a plain executable name");
    // An edition's own packages never update an edition that installs public releases.
    check(!edition.updateArchive || (*edition.updateArchive && !edition.publicUpdates), "own package source");

    const std::filesystem::path data(kiki::native::centralDataRoot());
    check(!data.empty() && data.filename() == L"KikiData", "data root keeps its folder name");
    check(data.wstring().size() > std::wcslen(edition.dataFolder) &&
          data.wstring().compare(data.wstring().size() - std::wcslen(edition.dataFolder),
                                 std::wstring::npos, edition.dataFolder) == 0, "data root follows the edition");

    check(accepts(edition.channel, kiki::product::runtime), "accepts its own runtime");
    {
        using kiki::native::vpx_package_source::acceptsRuntimeSource;
        const std::string next(64, kiki::engine::buildId[0] == 'b' ? 'c' : 'b');
        auto source = runtimeSource(edition.channel, kiki::product::runtime);
        source.replace(source.find(kiki::engine::buildId), 64, next);
        check(!acceptsRuntimeSource(source, digest), "the old app cannot accept the next runtime");
        check(acceptsRuntimeSource(source, digest, next), "a staged app can accept its own runtime");
        check(!acceptsRuntimeSource(source, std::string(64,'0'), next), "a matching build still requires the right bytes");
        check(!acceptsRuntimeSource(source, digest, {}), "an unknown target build is never a wildcard");
    }
    check(!accepts(std::string(edition.channel) + "-other", kiki::product::runtime), "rejects another channel");
    check(!accepts(edition.channel, std::string("other_") + kiki::product::runtime), "rejects another runtime");

    // The rule --check-release-config applies to the embedded update feeds.
    using kiki::product::embeddedFeedsAllowed;
    check(embeddedFeedsAllowed(false, L"", false) && embeddedFeedsAllowed(false, nullptr, false),
          "no feeds without public updates");
    check(!embeddedFeedsAllowed(false, L"https://example.invalid/feed.json", false), "default feed refused");
    check(!embeddedFeedsAllowed(false, L"", true), "runtime feed refused");
    check(embeddedFeedsAllowed(true, L"https://example.invalid/feed.json", true), "public editions may embed feeds");

    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument.rfind("reject=", 0) == 0)
            check(!accepts(argument.substr(7), kiki::product::runtime), "rejects the named channel");
        else if (argument == "no-public-updates")
            check(!edition.publicUpdates, "public releases unavailable");
        else
            check(false, "known argument");
    }
    if (failures) return 1;
    std::puts("edition ok");
    return 0;
}
