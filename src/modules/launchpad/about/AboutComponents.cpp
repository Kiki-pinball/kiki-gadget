#include "AboutComponents.h"

#include <windows.h>
#include <bcrypt.h>
#include <array>
#include <filesystem>
#include <map>
#include <sstream>

namespace kiki::native::about {
namespace {

std::wstring fileName(const std::wstring &path) {
    return std::filesystem::path(path).filename().wstring();
}

using Identity = std::map<std::string, std::string>;
Identity identity(const std::wstring &path, const char *component) {
    if (path.empty()) return {};
    HMODULE image = LoadLibraryExW(path.c_str(), nullptr,
        LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    if (!image) return {};
    Identity result;
    const auto resource = FindResourceW(image, MAKEINTRESOURCEW(27401), MAKEINTRESOURCEW(10));
    const auto bytes = resource ? SizeofResource(image, resource) : 0;
    const auto loaded = resource ? LoadResource(image, resource) : nullptr;
    const auto *data = loaded ? static_cast<const char *>(LockResource(loaded)) : nullptr;
    if (data && bytes && bytes <= 16384) {
        std::istringstream input(std::string(data, bytes));
        std::string line;
        while (std::getline(input, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            const auto at = line.find('=');
            if (at == line.npos || !result.emplace(line.substr(0, at), line.substr(at + 1)).second) {
                result.clear(); break;
            }
        }
    }
    FreeLibrary(image);
    if (result["schema"] != "1" || result["component"] != component) return {};
    return result;
}

std::wstring field(const Identity &id, const char *key) {
    const auto found = id.find(key);
    if (found == id.end()) return L"unknown";
    // Build fields are ASCII identifiers, not paths or user-provided prose.
    if (found->second.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.") != std::string::npos)
        return L"unknown";
    return {found->second.begin(), found->second.end()};
}

std::wstring revision(const Identity &id, const char *key = "revision", const char *dirtyKey = "dirty") {
    const auto value = field(id, key);
    if (value.size() != 40 || value.find_first_not_of(L"0123456789abcdef") != std::wstring::npos)
        return L"revision unknown";
    const auto dirty = field(id, dirtyKey);
    return value + (dirty == L"yes" ? L" + local changes" : dirty == L"no" ? L"" : L" (working-tree state unknown)");
}

std::wstring executablePath() {
    wchar_t path[32768];
    const DWORD count = GetModuleFileNameW(nullptr, path, 32768);
    return count && count < 32768 ? std::wstring(path, count) : std::wstring();
}

/* A digest row shows enough of the hash to compare by eye and the file it
 * belongs to; the full digest and path travel with the Copy button. */
ComponentRow digestRow(const std::wstring &label, const std::wstring &path,
                       const std::atomic<bool> *cancel) {
    ComponentRow row;
    row.label = label;
    if (path.empty()) {
        row.value = L"not selected";
        row.detail = row.label + L": not selected";
        return row;
    }
    const std::wstring digest = fileSha256Hex(path, cancel);
    if (digest.empty()) {
        row.value = L"not installed (" + fileName(path) + L")";
        row.detail = row.label + L": not installed  " + path;
        return row;
    }
    row.value = L"sha256 " + digest.substr(0, 16) + L"…  " + fileName(path);
    row.detail = row.label + L": sha256 " + digest + L"  " + path;
    return row;
}

}  // namespace

std::wstring fileSha256Hex(const std::wstring &path, const std::atomic<bool> *cancel) {
    if (path.empty() || (cancel && cancel->load())) return {};
    const auto file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
        nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    bool valid = BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM,
        nullptr, 0) >= 0 && BCryptCreateHash(algorithm, &hash, nullptr, 0,
                                            nullptr, 0, 0) >= 0;
    std::array<unsigned char, 64 * 1024> buffer{};
    while (valid) {
        if (cancel && cancel->load()) { valid = false; break; }
        DWORD count = 0;
        if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &count, nullptr)) {
            valid = false;
            break;
        }
        if (!count) break;
        valid = BCryptHashData(hash, buffer.data(), count, 0) >= 0;
    }
    std::array<unsigned char, 32> digest{};
    valid = valid && !(cancel && cancel->load()) &&
        BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) >= 0;
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    CloseHandle(file);
    if (!valid) return {};
    static constexpr wchar_t kHex[] = L"0123456789abcdef";
    std::wstring text;
    text.reserve(digest.size() * 2);
    for (unsigned char byte : digest) {
        text.push_back(kHex[byte >> 4]);
        text.push_back(kHex[byte & 0x0f]);
    }
    return text;
}

std::vector<ComponentRow> loadingComponentRows(const std::wstring &version,
                                               const InstalledComponents &installed) {
    std::vector<ComponentRow> rows;
    rows.push_back({L"Gadget", L"v" + version, L"Kiki Gadget " + version});
    const auto loading = [&](const std::wstring &label, const std::wstring &path) {
        const auto value = path.empty() ? std::wstring(L"not selected")
            : L"Loading...  " + fileName(path);
        return ComponentRow{label, value, label + L": " + value};
    };
    rows.push_back(loading(L"VPX plugin", installed.pluginLibrary));
    rows.push_back(loading(L"Kiki runtime", installed.runtimeLibrary));
    rows.push_back({L"Dynarmic", L"Loading...", L"Dynarmic: Loading..."});
    return rows;
}

std::vector<ComponentRow> componentRows(const std::wstring &version,
                                        const InstalledComponents &installed,
                                        const std::atomic<bool> *cancel) {
    if (cancel && cancel->load()) return {};
    auto rows = loadingComponentRows(version, installed);
    const auto gadgetPath = executablePath();
    const auto gadget = identity(gadgetPath, "kiki-gadget");
    const auto plugin = identity(installed.pluginLibrary, "kiki-vpx-plugin");
    const auto runtime = identity(installed.runtimeLibrary, "kiki");
    rows[0].value += L" / " + revision(gadget);
    rows[0].detail += L"\r\n  revision: " + revision(gadget) + L"\r\n  executable: " + gadgetPath;
    rows[0].detail += L"\r\n  sha256: " + fileSha256Hex(gadgetPath, cancel);
    rows[1] = digestRow(L"VPX plugin", installed.pluginLibrary, cancel);
    if (rows[1].value.rfind(L"sha256 ", 0) == 0) rows[1].value = revision(plugin);
    rows[1].detail += L"\r\n  revision: " + revision(plugin);
    if (cancel && cancel->load()) return {};
    rows[2] = digestRow(L"Kiki runtime", installed.runtimeLibrary, cancel);
    if (rows[2].value.rfind(L"sha256 ", 0) == 0) rows[2].value = revision(runtime);
    rows[2].detail += L"\r\n  revision: " + revision(runtime);
    auto engine = runtime;
    auto enginePath = installed.runtimeLibrary;
    rows[3].value = revision(engine, "dynarmic_revision", "dynarmic_dirty");
    rows[3].detail = L"Dynarmic: " + rows[3].value + L"\r\n  compiled into: " + enginePath;
    for (const auto &[name, id] : std::initializer_list<std::pair<const wchar_t *, Identity>>{
            {L"Gadget", gadget}, {L"plugin", plugin}, {L"runtime", engine}}) {
        rows[2].detail += L"\r\n  " + std::wstring(name) + L" header sha256: " + field(id, "api_header_sha256");
        if (id.count("api_source_revision"))
            rows[2].detail += L"\r\n  " + std::wstring(name) + L" header source (Kiki): " +
                revision(id, "api_source_revision", "api_source_dirty");
    }
    // Keep the complete revision in Copy details, including the dirty state.
    for (auto &row : rows) {
        const auto offset = row.value.find(L" / ");
        const auto start = offset == std::wstring::npos ? 0 : offset + 3;
        if (row.value.size() >= start + 40 &&
            row.value.substr(start, 40).find_first_not_of(L"0123456789abcdef") == std::wstring::npos)
            row.value.erase(start + 12, 28);
    }
    return cancel && cancel->load() ? std::vector<ComponentRow>{} : rows;
}

std::wstring clipboardText(const std::vector<ComponentRow> &rows) {
    std::wstring text;
    for (const ComponentRow &row : rows) text += row.detail + L"\r\n";
    return text;
}

}  // namespace kiki::native::about
