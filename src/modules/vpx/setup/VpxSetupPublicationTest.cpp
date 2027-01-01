// Publishes plugin packages into real temporary folders: fresh installation,
// update, files the new package no longer ships, a kept plugin.cfg, rollback
// after a failed readiness check, a caller that accepts the folder itself, and
// a folder that is not an intact installation. Writes only below a new folder
// in the temporary directory and leaves it behind.
#include "VpxSetupDetail.h"
#include "VpxSetup.h"
#include "VisualPinballInstallation.h"
#include "core/ProductEdition.h"
#include "modules/game_import/package/Package.h"

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <winioctl.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;
using namespace kiki::native;
using vpxsetup::detail::PublishOptions;

namespace {

int failures = 0;

void check(bool ok, const char *what) {
    if (ok) return;
    std::fprintf(stderr, "FAIL: %s\n", what);
    ++failures;
}

using Files = std::map<std::string, std::string>;

fs::path base;
int packages = 0;

void write(const fs::path &path, const std::string &bytes) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << bytes;
}

std::string read(const fs::path &path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), {}};
}

// A staging root holding kiki/ with these files and their SHA256SUMS.
fs::path package(const Files &files) {
    const fs::path root = base / ("package-" + std::to_string(++packages));
    std::string manifest;
    for (const auto &[name, bytes] : files) {
        const fs::path path = root / "kiki" / name;
        write(path, bytes);
        package::FileDigests digests;
        if (!package::hashFile(path.wstring(), &digests)) check(false, "fixture hashing");
        manifest += digests.sha256 + "  " + name + "\n";
    }
    write(root / "kiki" / "SHA256SUMS", manifest);
    return root;
}

// What the real checks require of every package, in tiny dummy bytes.
Files standard() {
    return {{kiki::product::edition.plugin, "plugin 1"},
            {kiki::product::runtime, "runtime 1"},
            {"libEGL.dll", "egl 1"},
            {"libGLESv2.dll", "gles 1"},
            {"assets/kikicontroller.vbs", "controller 1"},
            {"VPX_VERSION", "10.9\n"},
            {"KIKI_CHANNEL", std::string(kiki::product::edition.channel) + "\n"},
            {"plugin.cfg", "[configuration]\nname = Kiki\n"}};
}

// Every file below the folder by generic relative name.
Files snapshot(const fs::path &folder) {
    Files files;
    std::error_code ignored;
    for (fs::recursive_directory_iterator it(folder, ignored), end; it != end; it.increment(ignored))
        if (it->is_regular_file()) files[it->path().lexically_relative(folder).generic_string()] = read(it->path());
    return files;
}

bool exact(const fs::path &destination) {
    std::vector<std::wstring> problems;
    return vpxsetup::detail::verifyPackageManifest(destination, &problems, true);
}

bool leftovers(const fs::path &destination) {
    for (const auto &[name, bytes] : snapshot(destination))
        if (name.size() > 9 && (name.rfind(".kiki-old") == name.size() - 9 || name.rfind(".kiki-new") == name.size() - 9))
            return true;
    return false;
}

std::set<std::string> relative(const fs::path &destination, const std::vector<std::wstring> &changed) {
    std::set<std::string> names;
    for (const auto &path : changed) names.insert(fs::path(path).lexically_relative(destination).generic_string());
    return names;
}

struct Result {
    bool ok = false;
    std::wstring error;
    std::set<std::string> changed;
};

Result publish(const fs::path &root, const fs::path &destination, const std::wstring &transaction,
               const std::function<bool()> &ready = [] { return true; }, const PublishOptions &options = {}) {
    Result result;
    std::vector<std::wstring> changed, deferred;
    result.ok = vpxsetup::detail::publishPluginFiles(root, destination, transaction, ready, &result.error,
                                                     &changed, &deferred, options);
    result.changed = relative(destination, changed);
    check(deferred.empty(), "no deletion is deferred in a folder without loaded libraries");
    return result;
}

void hostUpdate() {
    using visual_pinball_update::InstallationChanges;
    const auto root = base / "host";
    const auto staged = root / "staged";
    const fs::path changed = "assets/parts/Light31.json";
    const fs::path same = "assets/materials/ombra.json";
    const fs::path added = "assets/new/part.json";
    const fs::path blocked = "VPinballX_BGFX64.exe";
    write(root / changed, "old");
    write(root / same, "same");
    write(root / blocked, "previous");
    write(staged / same, "same");
    write(staged / changed, "new");
    write(staged / added, "added");
    write(staged / blocked, "update");
    std::wstring error;
    InstallationChanges update;
    if (!update.begin(root, 4, error)) {
        check(false, "host: start update");
        return;
    }
    const auto hold = [&](const fs::path &relative) {
        const auto handle = CreateFileW((root / relative).c_str(), GENERIC_READ, FILE_SHARE_READ,
                                        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        check(handle != INVALID_HANDLE_VALUE, "host: hold file open without delete sharing");
        return handle;
    };
    const auto unchanged = hold(same);
    check(update.publish(staged / same, same, root, error) && fs::exists(staged / same),
          "host: leave identical files in place even when locked");
    CloseHandle(unchanged);
    const auto temporary = hold(changed);
    std::thread release([temporary] { Sleep(150); CloseHandle(temporary); });
    check(update.publish(staged / changed, changed, root, error) &&
          read(root / changed) == "new" && !fs::exists(staged / changed),
          "host: retry a transient lock and consume the staged file");
    release.join();
    check(update.publish(staged / added, added, root, error) &&
          read(root / added) == "added" && !fs::exists(staged / added),
          "host: move a new file into a new directory");
    const auto permanent = hold(blocked);
    check(!update.publish(staged / blocked, blocked, root, error) &&
          error.find(L"Cannot replace") != std::wstring::npos &&
          error.find(blocked.wstring()) != std::wstring::npos &&
          error.find(L"Windows error") != std::wstring::npos,
          "host: report the failed operation after persistent contention");
    CloseHandle(permanent);
    check(update.rollback(&error) && read(root / changed) == "old" &&
          !fs::exists((root / added).parent_path()) && read(root / blocked) == "previous",
          "host: restore originals and remove only newly installed files");
    InstallationChanges next;
    if (!next.begin(root, 1, error)) {
        check(false, "host: start retry");
        return;
    }
    check(next.publish(staged / blocked, blocked, root, error), "host: replace after unlock");
    next.commit();
    check(read(root / blocked) == "update", "host: commit replacement");
    for (const auto &entry : fs::directory_iterator(root))
        check(entry.path().filename().wstring().find(L".kiki-vpx-rollback-") != 0,
              "host: rollback and commit discard temporary originals");
}

void freshInstall() {
    const fs::path destination = base / "fresh" / "kiki";
    const Files files = standard();
    int asked = 0;
    const auto result = publish(package(files), destination, L"t1", [&] { ++asked; return true; });
    check(result.ok, "fresh: publication succeeds");
    check(asked == 1, "fresh: readiness asked once");
    Files expected = files;
    expected["SHA256SUMS"] = read(base / ("package-" + std::to_string(packages)) / "kiki" / "SHA256SUMS");
    check(snapshot(destination) == expected, "fresh: every package file arrives unchanged");
    check(result.changed.size() == expected.size(), "fresh: every file listed as changed");
    check(exact(destination), "fresh: exact inventory holds");
}

void changedFile() {
    const fs::path destination = base / "update" / "kiki";
    check(publish(package(standard()), destination, L"t1").ok, "update: first installation");
    Files files = standard();
    files["libEGL.dll"] = "egl 2";
    const auto result = publish(package(files), destination, L"t2");
    check(result.ok, "update: publication succeeds");
    check(read(destination / "libEGL.dll") == "egl 2", "update: changed file replaced");
    check(result.changed == std::set<std::string>{"SHA256SUMS", "libEGL.dll"},
          "update: only the changed file and the manifest are listed");
    check(!leftovers(destination), "update: no transaction files remain");
    check(exact(destination), "update: exact inventory holds");
}

void droppedFiles() {
    const fs::path destination = base / "dropped" / "kiki";
    Files previous = standard();
    previous["licenses/KEEP.txt"] = "kept notice";
    previous["licenses/OLD-NOTICE.txt"] = "old notice";
    previous["notices/legacy/LEGACY.txt"] = "legacy notice";
    check(publish(package(previous), destination, L"t1").ok, "dropped: first installation");
    Files files = previous;
    files.erase("licenses/OLD-NOTICE.txt");
    files.erase("notices/legacy/LEGACY.txt");
    bool renamed = false, exactDuringCheck = true;
    const auto result = publish(package(files), destination, L"t2", [&] {
        renamed = !fs::exists(destination / "licenses/OLD-NOTICE.txt") &&
                  fs::exists(destination / "licenses/OLD-NOTICE.txt.t2.kiki-old");
        exactDuringCheck = exact(destination);
        return true;
    });
    check(result.ok, "dropped: publication succeeds");
    check(renamed, "dropped: a retired file waits under its rollback name during the readiness check");
    // The exact inventory does not hold during the readiness check: this
    // transaction's rollback copies still lie beside the files. A readiness
    // check looks at the required files only, as inspect() does.
    check(!exactDuringCheck, "dropped: rollback copies exist during the readiness check");
    check(!fs::exists(destination / "licenses/OLD-NOTICE.txt"), "dropped: notice retired");
    check(!fs::exists(destination / "notices/legacy/LEGACY.txt"), "dropped: notice in a subfolder retired");
    check(!fs::exists(destination / "notices"), "dropped: folders emptied by the retirement are removed");
    check(read(destination / "licenses/KEEP.txt") == "kept notice", "dropped: shipped neighbour kept");
    check(result.changed.count("licenses/OLD-NOTICE.txt") && result.changed.count("notices/legacy/LEGACY.txt"),
          "dropped: retired files listed as changed");
    check(!leftovers(destination), "dropped: no transaction files remain");
    check(exact(destination), "dropped: exact inventory of the new manifest holds");
    files[kiki::product::edition.plugin] = "plugin 2";
    check(publish(package(files), destination, L"t3").ok, "dropped: a following update succeeds");
    check(exact(destination), "dropped: exact inventory holds after the following update");
}

void editedConfig() {
    const fs::path destination = base / "config" / "kiki";
    Files previous = standard();
    previous["licenses/OLD-NOTICE.txt"] = "old notice";
    check(publish(package(previous), destination, L"t1").ok, "config: first installation");
    const std::string edited = "[configuration]\nname = Kiki\nuser = edited\n";
    write(destination / "plugin.cfg", edited);
    Files files = standard();
    files["plugin.cfg"] = "[configuration]\nname = Kiki 2\n";
    auto result = publish(package(files), destination, L"t2");
    check(result.ok, "config: update with a newer plugin.cfg succeeds");
    check(read(destination / "plugin.cfg") == edited, "config: edited plugin.cfg kept");
    check(!result.changed.count("plugin.cfg"), "config: plugin.cfg not listed as changed");
    check(!fs::exists(destination / "licenses/OLD-NOTICE.txt"), "config: dropped notice retired");
    check(exact(destination), "config: exact inventory holds with the kept plugin.cfg");
    // A package without plugin.cfg does not retire the local configuration.
    files.erase("plugin.cfg");
    result = publish(package(files), destination, L"t3");
    check(result.ok, "config: update without plugin.cfg succeeds");
    check(read(destination / "plugin.cfg") == edited, "config: plugin.cfg never retired");
    check(!leftovers(destination), "config: no transaction files remain");
    check(exact(destination), "config: exact inventory holds without a shipped plugin.cfg");
}

void failedReadiness() {
    const fs::path destination = base / "rollback" / "kiki";
    Files previous = standard();
    previous["licenses/OLD-NOTICE.txt"] = "old notice";
    check(publish(package(previous), destination, L"t1").ok, "rollback: first installation");
    const Files before = snapshot(destination);
    Files files = standard();
    files["libEGL.dll"] = "egl 2";
    files["licenses/NEW-NOTICE.txt"] = "new notice";
    files["extras/EXTRA.txt"] = "extra";
    bool restored = false;
    PublishOptions options;
    options.restored = &restored;
    const auto result = publish(package(files), destination, L"t2", [] { return false; }, options);
    check(!result.ok, "rollback: failed readiness check fails the publication");
    check(restored, "rollback: reported as restored");
    check(snapshot(destination) == before, "rollback: every previous file back, the retired one included");
    check(exact(destination), "rollback: exact inventory of the old manifest holds");
}

void stuckRollback() {
    const fs::path destination = base / "stuck" / "kiki";
    check(publish(package(standard()), destination, L"t1").ok, "stuck: first installation");
    Files files = standard();
    files["extras/NEW.txt"] = "new file";
    bool restored = true;
    PublishOptions options;
    options.restored = &restored;
    HANDLE held = INVALID_HANDLE_VALUE;
    const auto result = publish(package(files), destination, L"t2", [&] {
        // A created file that cannot be removed while the rollback runs.
        held = CreateFileW((destination / "extras/NEW.txt").c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, 0, nullptr);
        return false;
    }, options);
    check(!result.ok, "stuck: failed readiness check fails the publication");
    check(held != INVALID_HANDLE_VALUE, "stuck: the created file was held");
    check(!restored, "stuck: a created file that stays is not reported as restored");
    if (held != INVALID_HANDLE_VALUE) CloseHandle(held);
}

void acceptedFolder() {
    const fs::path destination = base / "accepted" / "kiki";
    Files previous = standard();
    previous["licenses/OLD-NOTICE.txt"] = "old notice";
    check(publish(package(previous), destination, L"t1").ok, "accepted: first installation");
    int asked = 0;
    PublishOptions options;
    options.acceptExisting = [&](const fs::path &) { ++asked; return true; };
    const auto result = publish(package(standard()), destination, L"t2", [] { return true; }, options);
    check(result.ok, "accepted: publication succeeds");
    check(asked == 1, "accepted: the caller is asked about the folder");
    check(read(destination / "licenses/OLD-NOTICE.txt") == "old notice", "accepted: unshipped file left to the caller");
    check(!result.changed.count("licenses/OLD-NOTICE.txt"), "accepted: unshipped file not listed");
    check(!leftovers(destination), "accepted: no transaction files remain");
}

void foreignFile() {
    const fs::path destination = base / "foreign" / "kiki";
    check(publish(package(standard()), destination, L"t1").ok, "foreign: first installation");
    write(destination / "extra.txt", "not in the manifest");
    const Files before = snapshot(destination);
    Files files = standard();
    files["libEGL.dll"] = "egl 2";
    bool asked = false;
    const auto result = publish(package(files), destination, L"t2", [&] { asked = true; return true; });
    if (kiki::product::edition.publicUpdates) {
        check(result.ok && asked && exact(destination), "recognized Public folder: repaired despite extras");
        const auto saved = snapshot(destination.parent_path() / "Kiki-Recovery");
        check(saved.size() == 1 && saved.begin()->second == "not in the manifest", "unknown file kept outside plugin");
        return;
    }
    check(!result.ok, "foreign: refused");
    check(!result.error.empty(), "foreign: reason given");
    check(!asked, "foreign: no readiness check");
    check(snapshot(destination) == before, "foreign: nothing changed");
}

void publicRepairs() {
    const auto folder = base / "repair";
    const auto destination = folder / "plugins/kiki";
    const auto source = package(standard());
    check(publish(source, destination, L"first").ok, "repair: first install");
    const auto intact = snapshot(destination);
    for (const char *file : {kiki::product::edition.plugin, kiki::product::runtime, "KIKI_CHANNEL",
                             "assets/kikicontroller.vbs", "SHA256SUMS", "plugin.cfg"}) {
        fs::remove(destination / file);
        check(publish(source, destination, L"missing").ok && snapshot(destination) == intact,
              "repair: restore missing component");
    }
    for (const auto *file : {"KIKI_CHANNEL", "plugin.cfg"}) {
        write(destination / file, "");
        check(publish(source, destination, L"empty").ok && snapshot(destination) == intact,
              "repair: restore truncated channel and configuration");
    }
    check(!publish(source, destination, L"../outside").ok && snapshot(destination) == intact,
          "repair: reject unsafe transaction names");
    write(destination / "plugin.cfg", "user settings");
    write(destination / "SHA256SUMS", "incomplete");
    write(destination / kiki::product::runtime, "local bytes");
    write(destination / "assets/custom.txt", "my file");
    write(destination / "libEGL.dll.old.kiki-old", "unrecorded");
    const auto before = snapshot(destination);
    check(!publish(source, destination, L"rollback", [] { return false; }).ok &&
          snapshot(destination) == before, "repair: restore damaged bytes and extras on failure");
    check(publish(source, destination, L"again").ok && exact(destination), "repair: retry after rollback");
    check(read(destination / "plugin.cfg") == "user settings", "repair: config preserved");
    const auto recovery = snapshot(folder / "Kiki-Recovery");
    std::set<std::string> contents;
    for (const auto &item : recovery) contents.insert(item.second);
    check(contents.count("local bytes") && contents.count("my file") && contents.count("unrecorded"),
          "repair: unowned files and overrides saved outside plugins");

    write(destination / "KIKI_CHANNEL", "different\n");
    const auto foreign = snapshot(destination);
    check(!publish(source, destination, L"wrong").ok && snapshot(destination) == foreign,
          "repair: foreign marker overrides an otherwise valid receipt");
    fs::remove(destination / "KIKI_CHANNEL");
    write(destination / "SHA256SUMS", "not proof");
    const auto unknown = snapshot(destination);
    check(!publish(source, destination, L"ambiguous").ok && snapshot(destination) == unknown,
          "repair: no channel or recognizable receipt");
    const auto other = base / "unrelated" / "plugins/kiki";
    write(other / "other.dat", "data");
    check(!publish(source, other, L"unrelated").ok && read(other / "other.dat") == "data",
          "repair: no adoption of an unrelated installation");

    const auto locked = base / "busy" / "plugins/kiki";
    check(publish(source, locked, L"first").ok, "locked: first install");
    const auto lib = locked / kiki::product::edition.plugin;
    HANDLE held = CreateFileW(lib.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    check(held != INVALID_HANDLE_VALUE, "locked: allow rename but deny exclusive access");
    Files next = standard();
    next[kiki::product::edition.plugin] = "plugin 2";
    const auto upgrade = package(next);
    check(!publish(upgrade, locked, L"busy").ok && snapshot(locked) == intact,
          "locked: reject replacement before the first change");
    check(publish(source, locked, L"same").ok, "locked: no need to replace identical bytes");
    if (held != INVALID_HANDLE_VALUE) CloseHandle(held);
    check(publish(upgrade, locked, L"retry").ok && !leftovers(locked), "locked: update after exit");

    // VPX can close the file handle while the Windows loader still has the
    // library mapped. Map a copy of this test image without running it.
    wchar_t self[32768]{};
    const auto length = GetModuleFileNameW(nullptr, self, 32768);
    if (!length || length >= 32768 || !CopyFileW(self, lib.c_str(), FALSE)) {
        check(false, "mapped: copy test image");
        return;
    }
    HANDLE file = CreateFileW(lib.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE |
                              FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    HANDLE image = file == INVALID_HANDLE_VALUE ? nullptr :
        CreateFileMappingW(file, nullptr, PAGE_READONLY | SEC_IMAGE, 0, 0, nullptr);
    auto *view = image ? MapViewOfFile(image, FILE_MAP_READ, 0, 0, 0) : nullptr;
    if (image) CloseHandle(image);
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    check(view != nullptr, "mapped: map test image");
    if (view) {
        const auto loaded = snapshot(locked);
        check(!publish(source, locked, L"mapped").ok && snapshot(locked) == loaded,
              "mapped: reject library change with only a mapped image");
        UnmapViewOfFile(view);
        check(publish(source, locked, L"unloaded").ok && snapshot(locked) == intact,
              "mapped: repair after unloading the image");
    }
}

void deferredCleanup() {
    const auto root = base / "cleanup";
    const auto vpx = (root / L"VPinballX_BGFX64.exe").wstring();
    const auto config = (root / L"settings.ini").wstring();
    const auto plugin = root / L"plugins/kiki";
    const auto old = plugin / L"plugin.dll.1.kiki-old";
    const auto changed = plugin / L"plugin.dll.2.kiki-old";
    const auto outside = root / L"plugin.dll.3.kiki-old";
    const auto current = plugin / L"plugin.dll";
    for (const auto &path : {old, changed, outside, current}) {
        write(path, "rollback");
        package::FileDigests digest;
        check(package::hashFile(path.wstring(), &digest), "cleanup: hash previous file");
        const std::wstring value(digest.sha256.begin(), digest.sha256.end());
        check(WritePrivateProfileStringW(L"plugin-cleanup", path.c_str(), value.c_str(), config.c_str()),
              "cleanup: record previous file");
    }
    write(changed, "keep me");
    HANDLE held = CreateFileW(old.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    check(held != INVALID_HANDLE_VALUE, "cleanup: hold file");
    vpxsetup::cleanDeferredFiles(vpx, config);
    check(fs::exists(old), "cleanup: retain in-use rollback");
    if (held != INVALID_HANDLE_VALUE) CloseHandle(held);
    vpxsetup::cleanDeferredFiles(vpx, config);
    check(!fs::exists(old) && fs::exists(outside) && fs::exists(changed) && fs::exists(current),
          "cleanup: retry only inside this VPX with matching suffix and digest");
}

// A directory junction at link pointing to target, as mklink /J makes one.
bool junction(const fs::path &link, const fs::path &target) {
    std::error_code ignored;
    if (!fs::create_directory(link, ignored)) return false;
    HANDLE handle = CreateFileW(link.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return false;
    const std::wstring print = fs::absolute(target).wstring();
    const std::wstring substitute = std::wstring(L"\\?") + L"?\\" + print;
    const WORD substituteBytes = WORD(substitute.size() * sizeof(wchar_t));
    const WORD printBytes = WORD(print.size() * sizeof(wchar_t));
    std::vector<unsigned char> buffer(8 + 8 + substituteBytes + 2 + printBytes + 2);
    const auto put16 = [&](size_t at, WORD value) { buffer[at] = BYTE(value); buffer[at + 1] = BYTE(value >> 8); };
    const DWORD tag = IO_REPARSE_TAG_MOUNT_POINT;
    for (int i = 0; i < 4; ++i) buffer[i] = BYTE(tag >> (8 * i));
    put16(4, WORD(buffer.size() - 8));
    put16(8, 0);
    put16(10, substituteBytes);
    put16(12, WORD(substituteBytes + 2));
    put16(14, printBytes);
    std::memcpy(buffer.data() + 16, substitute.data(), substituteBytes);
    std::memcpy(buffer.data() + 16 + substituteBytes + 2, print.data(), printBytes);
    DWORD returned = 0;
    const bool ok = DeviceIoControl(handle, FSCTL_SET_REPARSE_POINT, buffer.data(), DWORD(buffer.size()), nullptr, 0,
                                    &returned, nullptr);
    CloseHandle(handle);
    return ok;
}

void redirectedFolder() {
    for (const bool accepted : {false, true}) {
        const fs::path destination = base / (accepted ? "redirected-accepted" : "redirected") / "kiki";
        check(publish(package(standard()), destination, L"t1").ok, "redirected: first installation");
        const fs::path outside = base / (accepted ? "outside-accepted" : "outside");
        write(outside / "kikicontroller.vbs", "outside");
        fs::remove_all(destination / "assets");
        if (!junction(destination / "assets", outside)) {
            check(false, "redirected: junction fixture");
            continue;
        }
        Files files = standard();
        files["assets/kikicontroller.vbs"] = "controller 2";
        PublishOptions options;
        if (accepted) options.acceptExisting = [](const fs::path &) { return true; };
        bool asked = false;
        const auto result = publish(package(files), destination, L"t2", [&] { asked = true; return true; }, options);
        check(!result.ok, "redirected: refused");
        check(result.error.find(L"assets") != std::wstring::npos, "redirected: the junction is named");
        check(!asked, "redirected: no readiness check");
        check(read(outside / "kikicontroller.vbs") == "outside", "redirected: nothing written outside");
        RemoveDirectoryW((destination / "assets").c_str());
    }
}

}  // namespace

int main() {
    base = fs::temp_directory_path() /
        ("vpx-publication-test-" + std::to_string(GetCurrentProcessId()) + "-" + std::to_string(GetTickCount64()));
    std::error_code failure;
    if (!fs::create_directories(base, failure)) {
        std::fprintf(stderr, "FAIL: cannot create the test folder\n");
        return 1;
    }
    hostUpdate();
    freshInstall();
    changedFile();
    droppedFiles();
    editedConfig();
    failedReadiness();
    acceptedFolder();
    stuckRollback();
    foreignFile();
    if (kiki::product::edition.publicUpdates) {
        publicRepairs();
        deferredCleanup();
    }
    redirectedFolder();
    if (failures) return 1;
    std::printf("vpx publication ok\n");
    return 0;
}
