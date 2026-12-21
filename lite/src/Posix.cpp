#include "Platform.h"
#include "core/ProductEdition.h"
#include "RomPlayer.h"
#include "Preferences.h"
#include <csignal>
#include "Strings.h"
#include "Staging.h"
#include "Transfer.h"

#include "modules/vpx/setup/VpxRelease.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
#ifdef __APPLE__
#include <crt_externs.h>
#endif

namespace kiki::lite {
const wchar_t *hostSelectionHint() {
#ifdef __APPLE__
    return strings::macHostHint;
#else
    return strings::linuxHostHint;
#endif
}

namespace {
char **environment() {
#ifdef __APPLE__
    return *_NSGetEnviron();
#else
    return environ;
#endif
}
}

namespace {
volatile std::sig_atomic_t stopRequested = 0;
void requestStop(int) { stopRequested = 1; }
}
bool ui::playerStopRequested() {
    static const auto previous = std::signal(SIGTERM,requestStop);
    (void)previous;
    return stopRequested != 0;
}

ui::PlayerProcess::~PlayerProcess() = default;

bool ui::PlayerProcess::running() {
    if (pid_ <= 0) return false;
    const auto result = waitpid(pid_,nullptr,WNOHANG);
    if (!result || (result < 0 && errno == EINTR)) return true;
    pid_ = -1;
    return false;
}

bool ui::PlayerProcess::stop() {
    if (!running()) return true;
    stopping_ = !kill(pid_,SIGTERM) || errno == ESRCH;
    return stopping_;
}

bool ui::PlayerProcess::start(const Table &game) {
    if (running()) return false;
    auto app = executablePath().string();
    if (app.empty()) return false;
    auto rom = game.rom.string();
    char mode[] = "--test-rom";
    char *args[] = {app.data(),mode,rom.data(),nullptr};
    pid_t pid{};
    if (posix_spawn(&pid,app.c_str(),nullptr,nullptr,args,environment())) return false;
    pid_ = pid;
    stopping_ = false;
    return true;
}

#ifdef KIKI_KIT_UPDATES
namespace kit {
bool restart(const fs::path &app) {
    char *args[] = {const_cast<char *>(app.c_str()),nullptr};
    pid_t pid{};
    return !app.empty() && posix_spawn(&pid,app.c_str(),nullptr,nullptr,args,environment()) == 0;
}
}
#endif
namespace platform {
namespace vpx = native::visual_pinball_update;
// Only fixed OS tools, no shell. The downloaded host is size- and SHA-256-
// checked before passing it to tar or the read-only disk image mount.
bool runTool(std::vector<std::string> args) {
    std::vector<char *> argv;
    for (auto &arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);
    pid_t pid{};
    if (posix_spawn(&pid, argv.front(), nullptr, nullptr, argv.data(), environment())) return false;
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) if (errno != EINTR) return false;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

std::vector<std::uint64_t> version(const fs::path &executable) {
    if (executable.filename() != "VPinballX_BGFX" || access(executable.c_str(), X_OK)) return {};
    std::ifstream input(executable, std::ios::binary);
    std::array<unsigned char, 20> header{};
    if (!input.read(reinterpret_cast<char *>(header.data()), header.size())) return {};
#ifdef __APPLE__
    constexpr auto os = "macos";
    if (header[0] != 0xcf || header[1] != 0xfa || header[2] != 0xed || header[3] != 0xfe) return {};
#else
    constexpr auto os = "linux";
    if (header[0] != 0x7f || header[1] != 'E' || header[2] != 'L' || header[3] != 'F' ||
        header[4] != 2 || header[5] != 1 || header[19] != 0) return {};
#if defined(__x86_64__)
    if (header[18] != 62) return {};
#elif defined(__aarch64__)
    if (header[18] != 183) return {};
#endif
#endif
    // Look for VPX's full build banner without running an untrusted selection.
    std::string chunk;
    std::array<char, 65536> buffer{};
    std::vector<std::uint64_t> found;
    while (input.read(buffer.data(), buffer.size()) || input.gcount()) {
        chunk.append(buffer.data(), static_cast<std::size_t>(input.gcount()));
        for (std::size_t pos = 0; (pos = chunk.find("v10.", pos)) != std::string::npos; ++pos) {
            if (pos && chunk[pos - 1] != '\0') continue;
            const auto end = chunk.find('\0', pos);
            if (end == std::string::npos || end - pos > 160) continue;
            auto parts = vpx::buildBannerVersion(std::string_view(chunk).substr(pos, end - pos), os);
            if (parts.empty()) continue;
            if (!found.empty() && found != parts) return {};
            found = std::move(parts);
        }
        if (chunk.size() > 161) chunk.erase(0, chunk.size() - 161);
    }
    return found;
}

bool hasKiki(const Installation &host) {
    const auto plugin = host.plugins / "kiki";
    std::error_code ec;
    for (const auto *file : {"assets/kikicontroller.vbs", "plugin.cfg",
                             product::edition.plugin, runtimeLibrary}) {
        if (!fs::is_regular_file(plugin / file, ec)) return false;
    }
    return true;
}

bool unpackHost(const fs::path &work, const fs::path &destination, Task &task, std::wstring &error) {
    const auto prefix = L"VPinballX-" + vpx::buildName();
    std::error_code ec;
#ifdef __APPLE__
    const auto archive = work / "vpx.dmg";
#if defined(__aarch64__)
    if (!downloadHost(prefix + L"-macos-arm64-Release.dmg", 92952218,
        "3e0a2f40661d6a1a101dac3a0680c32d243b1eccdec1312d310ee1419e2bdffb", archive, task, error))
        return false;
#else
    if (!downloadHost(prefix + L"-macos-x64-Release.dmg", 96656914,
        "534d631105f58008b6be729bf83d8b173b4676d309dbaeaec42054d00386edf5", archive, task, error))
        return false;
#endif
    if (!task.report(82, strings::openingDmg)) { error = strings::cancelled; return false; }
    const auto mount = work / "disk";
    if (!fs::create_directory(mount, ec) ||
        !runTool({"/usr/bin/hdiutil", "attach", "-readonly", "-nobrowse", "-quiet",
                  "-mountpoint", mount, archive})) {
        error = strings::openDmgError;
        return false;
    }
    const bool copied = runTool({"/usr/bin/ditto", mount / "VPinballX_BGFX.app", destination});
    if (!runTool({"/usr/bin/hdiutil", "detach", "-quiet", mount}) || !copied) {
        error = strings::copyDmgError;
        return false;
    }
#elif defined(__x86_64__)
    const auto archive = work / "vpx.tar.gz";
    if (!downloadHost(prefix + L"-linux-x64-Release.tar.gz", 109542726,
        "d584b3e4c68a1c82569896f43110e4e726ff81ee4a03bc9592861160be8a0b22", archive, task, error))
        return false;
    if (!task.report(82, strings::unpackingVpx)) { error = strings::cancelled; return false; }
    if (!fs::create_directory(destination, ec) ||
        !runTool({"/usr/bin/tar", "--no-same-owner", "-xzf", archive, "-C", destination})) {
        error = strings::unpackError;
        return false;
    }
#else
    error = strings::chooseCompatible;
    return false;
#endif
    return true;
}

// Only for the digest-pinned build input. Local updates use the folder picker.
bool unpackBundledTar(const fs::path &archive, const fs::path &destination, Task &task, std::wstring &error) {
    std::error_code ec;
    if (!task.report(10, strings::unpackKiki)) { error = strings::cancelled; return false; }
    if (!fs::create_directory(destination, ec) ||
        !runTool({"/usr/bin/tar", "--no-same-owner", "-xzf", archive, "-C", destination})) {
        error = strings::badBundle;
        return false;
    }
    return true;
}

bool unpackSupport(const fs::path &source, const fs::path &destination, Task &task, std::wstring &error,
                   unsigned start) {
    // POSIX plugin packages ship as tarballs. Accept the extracted kiki/
    // folder and copy only ordinary files into an isolated verification area.
    std::error_code ec;
    const auto root = fs::canonical(source, ec);
    if (ec || !fs::is_regular_file(root / "SHA256SUMS", ec) ||
        !fs::is_regular_file(root / "plugin.cfg", ec)) {
        error = strings::selectPluginFolder;
        return false;
    }
    const auto target = destination / "kiki";
    auto relative = fs::relative(target, root, ec);
    if (ec || relative.empty() || *relative.begin() != ".." || !fs::create_directories(target, ec)) {
        error = strings::distinctFolder;
        return false;
    }
    task.report(start, strings::copyingKiki);
    fs::recursive_directory_iterator it(root, ec), end;
    while (!ec && it != end) {
        if (task.cancelled) { error = strings::cancelled; return false; }
        const auto out = target / it->path().lexically_relative(root);
        task.report(start, strings::copyingKiki, native::wide(it->path().filename().string()));
        const auto status = it->symlink_status(ec);
        if (ec) break;
        if (fs::is_directory(status)) fs::create_directory(out, ec);
        else if (fs::is_regular_file(status)) fs::copy_file(it->path(), out, ec);
        else {
            error = strings::specialFile;
            return false;
        }
        if (!ec) it.increment(ec);
    }
    if (ec) { error = strings::copyError + native::wide(ec.message()); return false; }
    return true;
}
} // namespace platform
} // namespace kiki::lite
