#include "NodeLcdBank.h"
#include <windows.h>
#include <bcrypt.h>
#include <cstring>
#include <vector>

namespace kiki::native::node_lcd_bank {
namespace fs = std::filesystem;
namespace {
// KIKILCD1 is shared with kiki_node_lcd_bank.c. Only dense, standard
// 320x240 P6 images with an exact RGB565 representation are eligible.
constexpr char header[] = "P6\n320 240\n255\n";
constexpr unsigned pixels = 320 * 240;
struct File {
    HANDLE handle;
    ~File() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
};

struct Output {
    fs::path temp;
    HANDLE file = INVALID_HANDLE_VALUE;
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    ~Output() {
        if (hash) BCryptDestroyHash(hash);
        if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
        if (file != INVALID_HANDLE_VALUE) {
            CloseHandle(file);
            DeleteFileW(temp.c_str());
        }
    }
    bool open(const fs::path &path) {
        temp = path;
        temp += L".tmp-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64());
        file = CreateFileW(temp.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
        return file != INVALID_HANDLE_VALUE &&
            BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) == 0 &&
            BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) == 0;
    }
    bool append(const void *data, DWORD size) {
        DWORD written = 0;
        return BCryptHashData(hash, static_cast<PUCHAR>(const_cast<void *>(data)), size, 0) == 0 &&
            WriteFile(file, data, size, &written, nullptr) && written == size;
    }
    bool publish(const fs::path &path) {
        // Verify the complete temporary file once, before making it visible.
        // The runtime can then check just the timestamps and compact index.
        FILETIME modified{};
        GetSystemTimeAsFileTime(&modified);
        BYTE expected[32], actual[32];
        LARGE_INTEGER zero{};
        if (!append("KIKILCD1", 8) || !append(&modified, sizeof(modified)) ||
            BCryptFinishHash(hash, expected, sizeof(expected), 0) ||
            !SetFilePointerEx(file, zero, nullptr, FILE_BEGIN)) return false;
        BCryptDestroyHash(hash);
        hash = nullptr;
        if (BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0)) return false;
        std::vector<BYTE> buffer(1024 * 1024);
        DWORD read = 0;
        do {
            if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()), &read, nullptr) ||
                (read && BCryptHashData(hash, buffer.data(), read, 0))) return false;
        } while (read);
        if (BCryptFinishHash(hash, actual, sizeof(actual), 0) ||
            std::memcmp(expected, actual, sizeof(actual)) ||
            !SetFileTime(file, nullptr, nullptr, &modified)) return false;
        const bool closed = CloseHandle(file);
        file = INVALID_HANDLE_VALUE;
        if (closed && MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
        DeleteFileW(temp.c_str());
        return false;
    }
};

bool appendFrame(Output &out, const fs::path &path, std::vector<BYTE> &source,
                 std::vector<uint16_t> &packed, std::vector<uint64_t> &index) {
    File input{CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                           FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr)};
    FILE_BASIC_INFO basic{};
    BY_HANDLE_FILE_INFORMATION info{};
    DWORD read = 0;
    if (input.handle == INVALID_HANDLE_VALUE ||
        !GetFileInformationByHandleEx(input.handle, FileBasicInfo, &basic, sizeof(basic)) ||
        (basic.FileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
        !GetFileInformationByHandle(input.handle, &info) ||
        !ReadFile(input.handle, source.data(), static_cast<DWORD>(source.size()), &read, nullptr) ||
        read + 1 != source.size() || std::memcmp(source.data(), header, sizeof(header) - 1)) return false;
    const BYTE *p = source.data() + sizeof(header) - 1;
    for (auto &value : packed) {
        const unsigned r = p[0] >> 3, g = p[1] >> 2, b = p[2] >> 3;
        if ((r * 8 + r / 4) != p[0] || (g * 4 + g / 16) != p[1] || (b * 8 + b / 4) != p[2])
            return false;
        value = static_cast<uint16_t>((r << 11) | (g << 5) | b);
        p += 3;
    }
    index.insert(index.end(), {(uint64_t(info.nFileIndexHigh) << 32) | info.nFileIndexLow,
                              uint64_t(basic.LastWriteTime.QuadPart), uint64_t(basic.ChangeTime.QuadPart)});
    return out.append(packed.data(), pixels * 2);
}
}

bool prepareCache(const fs::path &data, const std::wstring &path, const artwork::Progress &progress) {
    if (!needsCache(data, path)) return true;
    const auto &pack = batmanPack();
    const auto root = artwork::root(data, pack);
    const auto dest = fs::path(path) / L"kiki-lcd-v1.rgb565";
    Output out;
    if (!out.open(dest)) return false;
    std::vector<BYTE> source(sizeof(header) + pixels * 3);
    std::vector<uint16_t> packed(pixels);
    std::vector<uint64_t> index;
    const auto count = pack.count - 1; // final entry is the readme
    for (unsigned i = 0; i < count; ++i) {
        if (progress && !progress(L"Building the Villain Vision cache", i * 100 / count)) return false;
        if (!appendFrame(out, root / pack.files[i].path, source, packed, index)) return false;
    }
    return (!progress || progress(L"Verifying the Villain Vision cache", 100)) &&
        out.append(index.data(), static_cast<DWORD>(index.size() * sizeof(uint64_t))) && out.publish(dest);
}
}
