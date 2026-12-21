#include "RuntimeRunEvidence.h"
#include "LinkedPlatforms.h"

#include <filesystem>
#include <fstream>

namespace kiki::native {
namespace {

bool writeText(const std::filesystem::path &path, const std::string &text,
               std::wstring *error) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        if (error) *error = L"Cannot write " + path.wstring();
        return false;
    }
    output.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!output) {
        if (error) *error = L"Cannot finish writing " + path.wstring();
        return false;
    }
    return true;
}

bool createEmpty(const std::filesystem::path &path, std::wstring *error) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (output) return true;
    if (error) *error = L"Cannot initialize " + path.wstring();
    return false;
}

const char *platformName(std::uint32_t platform) {
    const auto *item = linked::find(platform);
    return item ? item->name.data() : "unknown";
}

}  // namespace

bool prepareRuntimeRunEvidence(const std::wstring &directory,
                               const LaunchSettings &settings,
                               const std::wstring &canonicalProfileId,
                               std::uint32_t platform,
                               std::int64_t startedAtMs,
                               std::wstring *error) {
    if (directory.empty()) {
        if (error) *error = L"The runtime run directory is empty.";
        return false;
    }
    const std::filesystem::path root(directory);
    for (const wchar_t *name : {L"kiki.log", L"ic_server.log",
                                L"switch_input.log"}) {
        if (!createEmpty(root / name, error)) return false;
    }

    std::string info;
    info += "started_at_ms=" + std::to_string(startedAtMs) + "\n";
    info += "profile=" + utf8(canonicalProfileId) + "\n";
    info += "game=" + utf8(settings.gamePath) + "\n";
    info += "sysroot=" + utf8(settings.sysrootPath) + "\n";
    info += "state=" + utf8(settings.statePath) + "\n";
    info += "run_dir=" + utf8(directory) + "\n";
    info += "debug=" + std::to_string(settings.debugLogs ? 1 : 0) + "\n";
    info += "video_decode=" +
            std::to_string(settings.videoDecode ? 1 : 0) + "\n";
    if (!writeText(root / L"run_info.txt", info, error)) return false;

    std::string context;
    context += "debug=" + std::to_string(settings.debugLogs ? 1 : 0) + "\n";
    context += "profile_id=" + utf8(canonicalProfileId) + "\n";
    context += "platform=" + std::string(platformName(platform)) + "\n";
    context += "game_dir=" + utf8(directoryOf(settings.gamePath)) + "\n";
    context += "sysroot=" + utf8(settings.sysrootPath) + "\n";
    context += "state_dir=" + utf8(settings.statePath) + "\n";
    context += "run_dir=" + utf8(directory) + "\n";
    if (!writeText(root / L"run_context.conf", context, error)) return false;
    return writeText(root / L"run_start_ms.txt",
                     std::to_string(startedAtMs) + "\n", error);
}

bool archiveRuntimeSessionLog(const std::wstring &sessionLogPath,
                              const std::wstring &runDirectory) {
    if (sessionLogPath.empty() || runDirectory.empty()) return false;
    std::ifstream input(std::filesystem::path(sessionLogPath),
                        std::ios::binary);
    std::ofstream output(
        std::filesystem::path(runDirectory) / L"kiki.log",
        std::ios::binary | std::ios::trunc);
    if (!input || !output) return false;
    output << input.rdbuf();
    return input.eof() && output.good();
}

}  // namespace kiki::native
