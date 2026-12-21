#include "PinMameRoms.h"
#include "modules/game_import/archive/zip/Zip.h"
#include "platform/windows/PortableEnvironment.h"
#include "platform/windows/FileRevision.h"
#include <algorithm>
#include <cctype>
#include <cwctype>
#include <map>
#include <mutex>
#include <fstream>

namespace kiki::native::pinmame_roms {
namespace fs = std::filesystem;
namespace {
bool validArchive(const fs::path &path, std::wstring *error) {
    std::vector<zip::ArchiveMember> members;
    if (!zip::inspectArchive(path.wstring(), &members, error)) return false;
    for (const auto &member : members)
        if (!member.directory && member.uncompressedBytes &&
            fs::path(member.name).extension() != ".zip") return true;
    if (error) *error = L"The ZIP does not contain ROM data.";
    return false;
}
}

std::string resolvedName(const fs::path &table, const std::string &rom) {
    if (table.empty() || !table_script::validRomName(rom)) return {};
    const auto lower = [](std::string text) {
        std::transform(text.begin(), text.end(), text.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    };
    const auto name = lower(rom);
    const auto file = table.parent_path() / L"pinmame" / L"alias.txt";
    const auto revision = fileRevision(file);
    if (!revision) return name;
    struct Aliases { FileRevision revision; std::map<std::string, std::string> names; };
    static std::mutex mutex;
    static std::map<fs::path, Aliases> cache;
    std::lock_guard lock(mutex);
    auto found = cache.find(file);
    if (found == cache.end() || found->second.revision != *revision) {
        Aliases aliases{*revision, {}};
        std::ifstream input(file);
        if (!input) return {};
        std::string line;
        // Match libpinmame's first matching, case-insensitive alias mapping.
        while (std::getline(input, line)) {
            const auto start = line.find_first_not_of(" ,");
            if (start == std::string::npos || line[start] == '#') continue;
            const auto end = line.find_first_of(" ,", start);
            if (end == std::string::npos) continue;
            const auto target = line.find_first_not_of(" ,", end);
            auto value = target == std::string::npos ? std::string() :
                line.substr(target, line.find_first_of(" ,\r\n#;'", target) - target);
            value = lower(value);
            aliases.names.emplace(lower(line.substr(start, end - start)),
                table_script::validRomName(value) ? value : std::string());
        }
        if (input.bad() || fileRevision(file) != revision) return {};
        if (cache.size() >= 256) cache.clear();
        found = cache.insert_or_assign(file, std::move(aliases)).first;
    }
    const auto alias = found->second.names.find(name);
    return alias == found->second.names.end() ? name : alias->second;
}

fs::path requiredArchive(const fs::path &table, const std::string &rom) {
    return destination(table, resolvedName(table, rom));
}

fs::path destination(const fs::path &table, const std::string &rom) {
    if (table.empty() || !table_script::validRomName(rom)) return {};
    return table.parent_path() / L"pinmame" / L"roms" / (wide(rom) + L".zip");
}

bool available(const fs::path &table, const table_script::PinMameRom &rom) {
    if (rom.requirement == table_script::RomRequirement::None) return true;
    if (rom.requirement != table_script::RomRequirement::Required) return false;
    const auto file = requiredArchive(table, rom.name);
    std::error_code error;
    return !file.empty() && fs::is_regular_file(file, error) && !error &&
        fs::file_size(file, error) > 0 && !error && validArchive(file, nullptr);
}

bool availableCached(const fs::path &table, const table_script::PinMameRom &rom) {
    if (rom.requirement != table_script::RomRequirement::Required) return available(table, rom);
    const auto file = requiredArchive(table, rom.name);
    if (file.empty()) return false;
    const auto before = fileRevision(file);
    if (!before) return false;
    auto key = file.lexically_normal().wstring();
    std::transform(key.begin(), key.end(), key.begin(), std::towlower);
    static std::mutex mutex;
    static std::map<std::wstring, FileRevision> cache;
    {
        std::lock_guard lock(mutex);
        const auto found = cache.find(key);
        if (found != cache.end() && found->second == *before) return true;
    }
    const bool valid = available(table, rom);
    const bool stable = valid && fileRevision(file) == before;
    {
        std::lock_guard lock(mutex);
        cache.erase(key);
        if (stable) {
            if (cache.size() >= 256) cache.erase(cache.begin());
            cache.emplace(key, *before);
        }
    }
    return valid;
}

namespace {
/* A file called <set>.zip names the VPinMAME set it holds; anything else
 * (bundle names with spaces, server download ids) names no set. */
std::string romSetName(const std::wstring &fileName) {
    const fs::path path = fs::path(fileName).filename();
    if (_wcsicmp(path.extension().c_str(), L".zip") != 0) return {};
    auto name = utf8(path.stem().wstring());
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return table_script::validRomName(name) ? name : std::string{};
}

bool publish(const fs::path &source, const fs::path &table, const std::string &rom,
             std::wstring *error) {
    const auto target = destination(table, rom);
    if (target.empty()) { if (error) *error = L"The ROM name is invalid."; return false; }
    if (!validArchive(source, error)) return false;
    std::error_code failure;
    fs::create_directories(target.parent_path(), failure);
    // Publish only a complete ZIP. MoveFileW fails if the destination already
    // exists, including a ROM installed while this download was in progress.
    const auto staged = target.wstring() + L"." + std::to_wstring(GetCurrentProcessId()) +
        L"-" + std::to_wstring(GetTickCount64()) + L".partial";
    bool copied = !failure && fs::copy_file(source, staged, fs::copy_options::none, failure);
    if (copied && !MoveFileW(staged.c_str(), target.c_str())) {
        copied = false;
        failure = std::error_code(GetLastError(), std::system_category());
    }
    { std::error_code ignored; fs::remove(staged, ignored); }
    if (!copied && error) *error = L"Could not install " + target.wstring() + L": " +
        wide(failure.message()) + L". Existing ROMs are kept.";
    return copied;
}
}

bool install(const fs::path &download, const std::wstring &serverName,
             const fs::path &table, std::vector<std::string> *installed,
             std::wstring *error) {
    if (installed) installed->clear();
    /* The download decides the installed name; the finder's required set is
     * only a search guess. Whether a set works is VPX's decision at launch,
     * so nothing here compares names against that guess. */
    const auto whole = romSetName(serverName);
    if (!whole.empty() && validArchive(download, nullptr)) {
        if (!publish(download, table, whole, error)) return false;
        if (installed) installed->push_back(whole);
        return true;
    }
    /* Not itself a ROM ZIP: place every ROM-named .zip member of the bundle,
     * each under its own name, skipping sets already installed. */
    std::vector<zip::ArchiveMember> members;
    if (!zip::inspectArchive(download.wstring(), &members, error)) return false;
    size_t placed = 0;
    bool alreadyPresent = false;
    std::wstring failure;
    for (const auto &member : members) {
        if (member.directory) continue;
        const auto rom = romSetName(wide(member.name));
        if (rom.empty()) continue;
        if (member.uncompressedBytes > 128ULL * 1024 * 1024) {
            failure = L"The bundled " + wide(rom) + L".zip exceeds the 128 MB limit.";
            continue;
        }
        std::error_code ignored;
        if (fs::exists(destination(table, rom), ignored)) { alreadyPresent = true; continue; }
        const fs::path nested = download.wstring() + L".rom.zip";
        std::wstring memberError;
        if (!zip::extractNamedMember(download.wstring(), member.name, nested.wstring(), &memberError) ||
            !publish(nested, table, rom, &memberError)) {
            failure = memberError;
        } else {
            ++placed;
            if (installed) installed->push_back(rom);
        }
        fs::remove(nested, ignored);
    }
    if (placed) return true;
    if (error) {
        if (!failure.empty()) *error = failure;
        else if (alreadyPresent) *error = L"Every ROM ZIP in this download is already installed beside the table.";
        else *error = L"The download is not a ROM ZIP and contains none. No ROM was installed.";
    }
    return false;
}
} // namespace kiki::native::pinmame_roms
