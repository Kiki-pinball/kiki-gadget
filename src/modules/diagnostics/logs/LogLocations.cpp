#include "LogLocations.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <cstdio>
#include <fstream>
#include <cwctype>
#include <filesystem>
#include <string_view>

namespace fs = std::filesystem;

namespace kiki::native::log_locations {
namespace {

std::wstring trimmed(std::wstring_view value) {
    while (!value.empty() && (value.front() == L' ' || value.front() == L'\t'))
        value.remove_prefix(1);
    while (!value.empty() &&
           (value.back() == L' ' || value.back() == L'\t' ||
            value.back() == L'\r'))
        value.remove_suffix(1);
    return std::wstring(value);
}

std::wstring lowercase(std::wstring value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](wchar_t character) {
                       return static_cast<wchar_t>(std::towlower(character));
                   });
    return value;
}

// Values are trimmed but never comment-stripped: a Windows path legitimately
// contains characters like '#'.
std::wstring iniValue(const std::wstring &text, const std::wstring &section,
                      const std::wstring &key) {
    const std::wstring wantedSection = lowercase(section);
    const std::wstring wantedKey = lowercase(key);
    bool inSection = false;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos) end = text.size();
        const std::wstring line =
            trimmed(std::wstring_view(text).substr(start, end - start));
        if (line.size() >= 2 && line.front() == L'[' && line.back() == L']') {
            inSection = lowercase(trimmed(
                std::wstring_view(line).substr(1, line.size() - 2))) ==
                wantedSection;
        } else if (inSection && !line.empty() && line.front() != L';' &&
                   line.front() != L'#') {
            const size_t equal = line.find(L'=');
            if (equal != std::wstring::npos &&
                lowercase(trimmed(std::wstring_view(line).substr(0, equal))) ==
                    wantedKey)
                return trimmed(std::wstring_view(line).substr(equal + 1));
        }
        if (end == text.size()) break;
        start = end + 1;
    }
    return {};
}

std::wstring sanitizedPathSegment(std::wstring value) {
    for (wchar_t &character : value)
        if (character < 0x20 ||
            std::wstring_view(L"<>:\"/\\|?*").find(character) !=
                std::wstring_view::npos)
            character = L'_';
    while (!value.empty() && (value.back() == L'.' || value.back() == L' '))
        value.pop_back();
    return value;
}

std::wstring withoutTrailingSeparators(std::wstring path) {
    while (!path.empty() && (path.back() == L'\\' || path.back() == L'/'))
        path.pop_back();
    return path;
}

}  // namespace

std::wstring vpxPreferencesDirectory(
    const std::wstring &vpxExecutableDirectory,
    const std::wstring &appDataDirectory,
    const std::function<bool(const std::wstring &)> &fileExists) {
    if (!vpxExecutableDirectory.empty() && fileExists &&
        fileExists((fs::path(vpxExecutableDirectory) / L"VPinballX.ini")
                       .wstring()))
        return vpxExecutableDirectory;
    if (appDataDirectory.empty()) return {};
    return (fs::path(appDataDirectory) / L"VPinballX" / L"10.9").wstring();
}

std::wstring vpxRunDirectory(
    const std::wstring &tableIniText,
    const std::wstring &vpxExecutableDirectory,
    const std::wstring &appDataDirectory,
    const std::function<bool(const std::wstring &)> &fileExists) {
    const fs::path preferences(vpxPreferencesDirectory(
        vpxExecutableDirectory, appDataDirectory, fileExists));
    fs::path base(iniValue(tableIniText, L"Plugin.Kiki", L"DebugPath"));
    if (base.empty()) {
        if (preferences.empty()) return {};
        base = preferences / L"kiki";
    } else if (base.is_relative()) {
        if (preferences.empty()) return {};
        base = preferences / base;
    }
    return (base / L"run").wstring();
}

std::wstring vpxSessionDirectory(const std::wstring &runRoot,
                                 const std::wstring &profileId) {
    if (runRoot.empty() || profileId.empty()) return runRoot;
    const auto profileRoot = fs::path(runRoot) / sanitizedPathSegment(profileId);
    const auto newest = newestRunDirectory(profileRoot.wstring());
    return newest.empty() ? runRoot : newest;
}

std::wstring createRunDirectory(const std::wstring &runsRoot) {
    if (runsRoot.empty()) return {};
    std::error_code error;
    fs::create_directories(fs::path(runsRoot), error);
    if (error) return {};
    const auto now = std::chrono::system_clock::now();
    const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()).count();
    const std::time_t seconds = std::chrono::system_clock::to_time_t(now);
    std::tm local{};
    localtime_s(&local, &seconds);
    wchar_t stamp[48]{};
    swprintf_s(stamp, L"%04d%02d%02d-%02d%02d%02d-%03d",
               local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
               local.tm_hour, local.tm_min, local.tm_sec,
               static_cast<int>(millis % 1000));
    for (unsigned attempt = 0; attempt < 10000; ++attempt) {
        wchar_t suffix[12]{};
        swprintf_s(suffix, L"-%04u", attempt);
        const auto directory = fs::path(runsRoot) / (std::wstring(stamp) + suffix);
        if (fs::create_directory(directory, error)) return directory.wstring();
        if (error) return {};
    }
    return {};
}

bool collectExistingCrashDump(const std::wstring &runDirectory,
                              const std::wstring &dumpDirectory) {
    if (runDirectory.empty() || dumpDirectory.empty()) return false;
    const auto manifest = fs::path(runDirectory) / L"host-session.txt";
    std::ifstream input(manifest, std::ios::binary);
    std::string pid, host, line;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.rfind("pid=", 0) == 0) pid = line.substr(4);
        if (line.rfind("host_path=", 0) == 0) host = line.substr(10);
    }
    if (pid.empty() || pid.size() > 10 || pid.find_first_not_of("0123456789") != std::string::npos || host.empty())
        return false;
    fs::path executable;
    try { executable = fs::u8path(host).filename(); }
    catch (const fs::filesystem_error &) { return false; }
    if (executable.empty() || executable.extension() != L".exe") return false;
    const auto name = executable.wstring() + L"." + std::wstring(pid.begin(), pid.end()) + L".dmp";
    const auto source = fs::path(dumpDirectory) / name;
    std::error_code error;
    const auto started = fs::last_write_time(manifest, error);
    if (error) return false;
    const auto dumped = fs::last_write_time(source, error);
    if (error || dumped < started || !fs::is_regular_file(source, error) || error) return false;
    const auto destination = fs::path(runDirectory) / name;
    if (fs::is_regular_file(destination, error) && !error) return true;
    error.clear();
    return fs::copy_file(source, destination, fs::copy_options::none, error) && !error;
}

std::wstring localRunsRoot(const std::wstring &stateDirectory,
                           const std::wstring &profileId) {
    const std::wstring state = withoutTrailingSeparators(stateDirectory);
    if (state.empty()) return {};
    const size_t separator = profileId.find(L'/');
    const std::wstring game = sanitizedPathSegment(
        separator == std::wstring::npos ? profileId
                                        : profileId.substr(0, separator));
    if (game.empty()) return {};
    const std::wstring version = sanitizedPathSegment(
        separator == std::wstring::npos ? std::wstring()
                                        : profileId.substr(separator + 1));
    fs::path root = fs::path(state).parent_path() / L"runs" / game;
    if (!version.empty()) root /= version;
    return root.wstring();
}

std::wstring newestRunDirectory(const std::wstring &runsRoot) {
    if (runsRoot.empty()) return {};
    std::error_code failure;
    std::wstring newest;
    for (const fs::directory_entry &entry :
         fs::directory_iterator(fs::path(runsRoot), failure)) {
        if (failure) return {};
        if (!entry.is_directory(failure) || failure) {
            failure.clear();
            continue;
        }
        const std::wstring name = entry.path().filename().wstring();
        if (name > newest) newest = name;
    }
    return newest.empty() ? std::wstring()
                          : (fs::path(runsRoot) / newest).wstring();
}

}  // namespace kiki::native::log_locations
