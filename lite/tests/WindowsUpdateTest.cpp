// The test executable carries a VPX version resource. Its copy is only
// inspected, never launched, and the restart callback is a local fixture.
#include "Actions.h"
#include "Platform.h"
#include "modules/updates/sources/WindowsApplication.h"
#include "modules/vpx/setup/VpxSetupDetail.h"
#include "EngineBuild.h"

#include <fstream>
#include <iostream>
#include <map>

namespace fs = std::filesystem;
using namespace kiki::lite;
using namespace kiki::native;

namespace {
void write(const fs::path &path, const std::string &data) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << data;
}
void packageFiles(const fs::path &root, const std::string &version) {
    std::string receipt;
    const std::map<std::string, std::string> files{
        {"plugin.cfg", "[configuration]\nid = \"Kiki\"\n"},
        {kiki::product::edition.plugin, "plugin " + version}, {kiki::product::runtime, "runtime " + version},
        {"libEGL.dll", "egl"}, {"libGLESv2.dll", "gles"}, {"KIKI_CHANNEL", "public\n"},
        {"VPX_VERSION", "10.9\n"}, {"assets/kikicontroller.vbs", "script"}};
    for (const auto &[name, data] : files) {
        write(root / name, data);
        receipt += pipeline::hash(root / name) + "  " + name + "\n";
    }
    write(root / "SHA256SUMS", receipt);
}
}

#define CHECK(condition) do { if (!(condition)) { \
    std::cerr << "Failed at line " << __LINE__ << ": " << #condition << "\n"; \
    std::wcerr << error << L"\n"; return 1; } } while (false)

int main(int argc, char **argv) {
    std::wstring error;
    CHECK(argc == 2);
    const auto lite = fs::absolute(argv[1]);
    CHECK(windows_app::engineBuild(lite) == kiki::engine::buildId);
    Staging work;
    CHECK(work.begin(fs::temp_directory_path(), error));
    const auto root = work.path();
    const auto hostFile = root / "VPinballX_BGFX64.exe";
    fs::copy_file(fs::absolute(argv[0]), hostFile);
    write(root / "scripts/core.vbs", "core");
    write(root / "scripts/VPMKeys.vbs", "keys");
    const auto plugin = root / "plugins/kiki";
    packageFiles(plugin, "old");
    const auto runtime = plugin / kiki::product::runtime;
    const auto old = pipeline::hash(runtime);
    fs::remove(runtime);
    Installation host;
    CHECK(inspectHost(hostFile, host, error) && !host.hasKiki);
    Task task;
    bool changed = false;
    UpdateOffer repair{"fixture", [](const fs::path &path, fs::path &staged, Task &, std::wstring &) {
        staged = path / "package";
        packageFiles(staged / "kiki", "old");
        return true;
    }};
    CHECK(updateSupport(repair, host, changed, task, error) && changed && host.hasKiki);
    CHECK(pipeline::hash(runtime) == old && platform::hasKiki(host));
    actions::Download files;
    CHECK(files.work.begin(root, error));
    files.application = lite;
    CHECK(actions::prepareSupport({}, host, files, task, error) && files.supportRoot.empty());
    files.application = hostFile;
    CHECK(!actions::prepareSupport({}, host, files, task, error));
    files.application = lite;
    files.supportHost = hostFile;
    files.supportRoot = files.work.path() / "package";
    const auto staged = files.supportRoot / "kiki";
    packageFiles(staged, "next");
    const auto next = pipeline::hash(staged / kiki::product::runtime);
    files.supportReceipt = pipeline::hash(staged / "SHA256SUMS");
    int attempts = 0;
    bool installedAtRestart = false;
    const auto restart = [&](std::wstring &why) {
        ++attempts;
        installedAtRestart = pipeline::hash(runtime) == next;
        if (attempts == 1) { why = L"restart failed"; return false; }
        return true;
    };
    CHECK(!actions::applyWithSupport(files, host, restart, error) && error == L"restart failed");
    CHECK(attempts == 1 && installedAtRestart && pipeline::hash(runtime) == old);
    CHECK(vpxsetup::detail::verifyPackageManifest(plugin, nullptr, true));
    packageFiles(staged, "changed after verification");
    CHECK(!actions::applyWithSupport(files, host, restart, error) && attempts == 1);
    CHECK(pipeline::hash(runtime) == old);
    packageFiles(staged, "next");
    CHECK(actions::applyWithSupport(files, host, restart, error) && attempts == 2);
    CHECK(pipeline::hash(runtime) == next && vpxsetup::detail::verifyPackageManifest(plugin, nullptr, true));
    write(plugin / "KIKI_CHANNEL", "another edition");
    CHECK(!updateSupport(repair, host, changed, task, error) && pipeline::hash(runtime) == next);
    std::cout << "Lite repair and restart rollback verified\n";
    return 0;
}
