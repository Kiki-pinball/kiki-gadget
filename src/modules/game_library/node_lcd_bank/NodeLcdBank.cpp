#include "NodeLcdBank.h"
#include "BatmanBankFiles.inc"
#include "core/SignedUpdateContract.h"
#include <algorithm>
#include <vector>
#include "modules/vpx/companion_files/CompanionFiles.h"
#include "modules/updates/installation/FrontendMaintenance.h"
#include "platform/windows/PortableEnvironment.h"

namespace kiki::native::node_lcd_bank {
namespace fs = std::filesystem;
namespace {
constexpr wchar_t folder[] = L"batman66-villain_tv";
constexpr char revision[] = "328ae79a8beb241a9d3dc991ac5b72cdbda2c1b48942826933501ae3fcae1bb4";
constexpr unsigned frameCount = 3325;
constexpr uint64_t frameBytes = 230415;
struct Catalog {
    std::vector<std::wstring> names;
    std::vector<artwork::File> files;
    Catalog() {
        for (unsigned i = 0; i < frameCount; ++i)
            names.push_back(std::wstring(folder) + L"/" + std::to_wstring(i) + L".ppm");
        for (const auto &name : names) files.push_back({name.c_str(), frameBytes});
        files.push_back({L"batman66-villain_tv/readme.txt", 750});
    }
};
}
const artwork::Pack &batmanPack() {
    static const Catalog catalog;
    static const artwork::Pack pack{L"batman66-villain-vision-flash-328ae79a",
        L"VillainVision-Flash-Kiki.zip", revision, revision, 206543850,
        frameCount * frameBytes + 750, catalog.files.data(), static_cast<unsigned>(catalog.files.size())};
    return pack;
}

bool fullBankIdentity(std::string_view text) {
    return text.find("\nnode_lcd_rgb565_320x240=1\n") != std::string_view::npos ||
           text.find("\nnode_lcd_rgb565_320x240=1\r\n") != std::string_view::npos;
}
bool supportsFullBank(const fs::path &emulator) {
    // Read the actual emulator resource, without executing DLL code or
    // assuming the dispatcher's ABI version identifies the media limit.
    if (!emulator.is_absolute()) return false;
    HMODULE module = LoadLibraryExW(emulator.c_str(), nullptr,
        LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!module) return false;
    const auto resource = FindResourceW(module, MAKEINTRESOURCEW(27401), MAKEINTRESOURCEW(10));
    const auto handle = resource ? LoadResource(module, resource) : nullptr;
    const auto bytes = handle ? static_cast<const char *>(LockResource(handle)) : nullptr;
    const bool capable = bytes && fullBankIdentity({bytes, SizeofResource(module, resource)});
    FreeLibrary(module);
    return capable;
}

bool supports(std::wstring_view profile) { return profile == batmanProfile; }
std::wstring profileForImage(std::string_view game, std::string_view version) {
    return (game == "batman" || game == "BATMAN_66" || game == "batman_66") && version == "1.14.0"
        ? batmanProfile : L"";
}
namespace {
using Names = std::vector<std::wstring>;
const Names &oldNames() {
    static const Names names = [] {
        Names result;
        for (const auto &file : batmanFiles) {
            const fs::path name(file.path);
            if (name.parent_path() == L"bank") result.push_back(name.filename().wstring());
        }
        std::sort(result.begin(), result.end());
        return result;
    }();
    return names;
}
const Names &fullNames() {
    static const Names names = [] {
        Names result;
        for (unsigned i = 0; i < frameCount; ++i) result.push_back(std::to_wstring(i) + L".ppm");
        std::sort(result.begin(), result.end());
        return result;
    }();
    return names;
}
// Loose PPM headers may contain comments or extra whitespace. Discover by
// name without opening pixels on the launch thread. Only managed artwork
// has a fixed file inventory matching the installed pack.
Names frames(const fs::path &directory, bool managedPack) {
    Names names;
    WIN32_FIND_DATAW entry{};
    const auto pattern = directory / L"*.ppm";
    const HANDLE search = FindFirstFileExW(pattern.c_str(), FindExInfoBasic, &entry,
        FindExSearchNameMatch, nullptr, FIND_FIRST_EX_LARGE_FETCH);
    if (search == INVALID_HANDLE_VALUE) return {};
    struct CloseSearch {
        HANDLE handle;
        ~CloseSearch() { FindClose(handle); }
    } close{search};
    do {
        if ((entry.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
            names.size() >= frameCount) return {};
        if (managedPack && (entry.nFileSizeHigh || entry.nFileSizeLow != frameBytes)) return {};
        names.emplace_back(entry.cFileName);
    } while (FindNextFileW(search, &entry));
    if (GetLastError() != ERROR_NO_MORE_FILES) return {};
    std::sort(names.begin(), names.end());
    return names;
}
fs::path managed(const fs::path &data) { return artwork::root(data, batmanPack()) / folder; }
fs::path receipt(const fs::path &data, const fs::path &path) {
    if (companion_files::samePath(path, managed(data))) return managed(data).parent_path() / L".complete";
    return data / L"assets" / L"batman66-external.verified";
}
std::string stamp(const fs::path &data, const fs::path &path) {
    return companion_files::samePath(path, managed(data)) ? revision
        : std::string(revision) + " " + utf8(path.lexically_normal().wstring());
}
bool verified(const fs::path &data, const fs::path &path) {
    std::ifstream input(receipt(data, path), std::ios::binary);
    std::string line;
    return std::getline(input, line) && line == stamp(data, path);
}
bool recognize(const fs::path &path, bool full, bool *match, std::wstring *error,
               const artwork::Progress &progress) {
    // SHA-256 of concatenated lowercase SHA-256 hex strings, sorted by
    // filename. This only runs on first discovery, never for a stamped bank.
    const auto &names = full ? fullNames() : oldNames();
    std::string hashes, hash;
    unsigned n = 0;
    for (const auto &name : names) {
        if (progress && !progress(L"Checking TV images", n++ * 100 / names.size())) return false;
        if (!update::sha256File((path / name).wstring(), &hash, error)) return false;
        hashes += hash;
    }
    if (!update::sha256Bytes(hashes, &hash, error)) return false;
    *match = hash == (full ? "6361cdb18f400b00d34c4f29652402e97b3b26b58af01c6aaf9955baca62a1f9"
                          : "7204e943980cec998df690161fc8e43e8a4bdaf248f43e5dd7eb6bcfc770a01b");
    return true;
}
}
static std::wstring tableSetting(const fs::path &table) {
    if (table.empty()) return {};
    const auto ini = companion_files::existing(table, companion_files::Kind::Ini);
    return ini.empty() ? L"" : maintenance::readIniValue(ini.wstring(), L"Plugin.Kiki", L"NodeLcdBankPath");
}
bool needsCache(const fs::path &data, const std::wstring &path) {
    if (path.empty() || !companion_files::samePath(path, managed(data)) || !verified(data, path))
        return false;
    std::error_code ec;
    const auto size = fs::file_size(managed(data) / L"kiki-lcd-v1.rgb565", ec);
    return ec || size != 16ULL + frameCount * (24ULL + 320 * 240 * 2);
}
Selection resolve(const fs::path &data, const std::wstring &profile, const fs::path &table, bool capable) {
    if (!supports(profile)) return {};
    const auto setting = tableSetting(table);
    const auto shared = managed(data);
    const auto old = data / L"assets/batman66-villain-vision-0.0.2/bank";
    const auto inspect = [&](const fs::path &path, const Names &names) -> Selection {
        if (names == fullNames()) {
            if (!capable) return {{}, L"Update Kiki to use the full Villain Vision bank.", Action::Keep, setting};
            return {path.wstring(), {}, verified(data, path) ? Action::Keep : Action::InspectFull, setting};
        }
        if (names == oldNames()) return {path.wstring(), {}, capable ? Action::InspectOld : Action::Keep, setting};
        return {path.wstring(), {}, Action::Keep, setting};
    };
    if (!setting.empty()) {
        fs::path path(setting);
        if (path.is_relative()) path = table.parent_path() / path;
        path = path.lexically_normal();
        const bool isShared = companion_files::samePath(path, shared);
        const bool isOld = companion_files::samePath(path, old);
        const auto names = frames(path, isShared || isOld);
        if ((isShared && names != fullNames()) || (isOld && names.empty()))
            return {{}, L"The managed Villain Vision images are missing or incomplete.",
                    capable ? Action::Fetch : Action::Keep, setting};
        std::error_code ec;
        if (!fs::is_directory(path, ec) || ec)
            return {{}, L"The table's NodeLcdBankPath folder is missing: " + path.wstring(), Action::Repair, setting};
        return inspect(path, names);
    }
    if (!table.empty()) {
        for (const auto *child : {folder, L"bank"}) {
            const auto path = table.parent_path() / child;
            const auto names = frames(path, false);
            if (names == fullNames() || names == oldNames()) return inspect(path, names);
        }
    }
    if (capable && frames(shared, true) == fullNames()) return inspect(shared, fullNames());
    if (frames(old, true) == oldNames()) return inspect(old, oldNames());
    return {{}, {}, capable ? Action::Fetch : Action::Keep, {}};
}
bool ensure(const fs::path &data, const Selection &selection, const fs::path &archive,
            std::wstring *ready, std::wstring *error, const artwork::Progress &progress) {
    ready->clear();
    if (selection.action == Action::Keep) { *ready = selection.path; return true; }
    if (selection.action == Action::InspectOld || selection.action == Action::InspectFull) {
        const bool full = selection.action == Action::InspectFull;
        bool match = false;
        if (!recognize(selection.path, full, &match, error, progress)) return false;
        if (!match) return true; // user artwork, never switch or download
        if (full) {
            const auto file = receipt(data, selection.path);
            std::error_code ec;
            fs::create_directories(file.parent_path(), ec);
            std::ofstream output(file, std::ios::binary);
            output << stamp(data, selection.path) << '\n';
            output.close();
            if (!output) { *error = L"Could not save the TV artwork verification."; return false; }
            *ready = selection.path;
            return true;
        }
    }
    const auto path = managed(data);
    if (frames(path, true) == fullNames()) {
        if (!verified(data, path))
            return ensure(data, {path.wstring(), {}, Action::InspectFull, {}}, archive, ready, error, progress);
    } else {
        const bool ok = archive.empty()
            ? artwork::download(data, batmanPack(), error, progress, driveFileId)
            : artwork::install(data, batmanPack(), archive, error, progress);
        if (!ok) return false;
    }
    *ready = path.wstring();
    return true;
}
bool activate(const fs::path &table, const Selection &before, const std::wstring &ready, std::wstring *error) {
    if (table.empty() || ready.empty() || before.setting != tableSetting(table)) return true;
    return configureTable(table, ready, error, !before.setting.empty() && ready != before.path);
}
bool configureTable(const fs::path &table, const std::wstring &bank, std::wstring *error, bool replaceMissingSetting) {
    if (table.empty() || bank.empty()) return true;
    if (companion_files::existing(table, companion_files::Kind::Ini).empty() &&
        !maintenance::createProfileSidecar(table.wstring(), "batman", "1.14.0", nullptr, error)) return false;
    const auto ini = companion_files::destination(table, companion_files::Kind::Ini);
    if (!replaceMissingSetting && !maintenance::readIniValue(ini.wstring(), L"Plugin.Kiki", L"NodeLcdBankPath").empty()) return true;
    const auto adjacent = table.parent_path() / L"bank";
    const auto value = companion_files::samePath(adjacent, fs::path(bank)) ? L"bank" : bank;
    return maintenance::setIniValue(ini.wstring(), L"Plugin.Kiki", L"NodeLcdBankPath", value, error);
}
}
