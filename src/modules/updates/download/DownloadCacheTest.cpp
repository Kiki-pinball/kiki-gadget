// Windows offline regression test. Link with the normal download implementation.
// The complete .part fixtures skip HTTP. No publisher, game data or account is used.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "Download.h"
#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>

namespace {
namespace fs = std::filesystem;
using namespace kiki::native;

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "Check failed at %d: %s\n", __LINE__, #expr); return 1; } } while (false)

struct Fixture {
    fs::path directory;
    ~Fixture() {
        std::error_code ignored;
        for (const auto *name : {"cached", "fresh.part", "fresh"})
            fs::remove(directory / name, ignored);
        fs::remove(directory, ignored);
    }
};

bool writeSample(const fs::path &path) {
    std::ofstream file(path, std::ios::binary);
    file << "abc";
    file.close();
    return file.good();
}
} // namespace

int main() {
    const auto dir = fs::temp_directory_path() /
        ("kiki-download-check-" + std::to_string(GetCurrentProcessId()));
    CHECK(fs::create_directory(dir));
    Fixture cleanup{dir};
    const auto existing = dir / "cached";
    const auto fresh = dir / "fresh";
    const auto part = dir / "fresh.part";
    const std::string sha1 = "a9993e364706816aba3e25717850c26c9cd0d89d";
    const std::string sha256 = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    std::atomic<bool> cancel{false};
    std::wstring error;
    const auto check = [&](std::uint64_t bytes, DownloadChecksum kind, const std::string &digest) {
        return verifyLocalDownload(existing.wstring(), bytes, kind, digest, cancel, &error);
    };
    CHECK(!check(3, DownloadChecksum::Sha1, sha1));
    CHECK(writeSample(existing));
    CHECK(!check(0, DownloadChecksum::Sha1, sha1));
    CHECK(!check(4, DownloadChecksum::Sha1, sha1));
    CHECK(!check(3, DownloadChecksum::Sha1, std::string(40, '0')));
    CHECK(!check(3, DownloadChecksum::Sha256, sha1));
    CHECK(!check(3, DownloadChecksum::Sha256, std::string(64, '0')));
    CHECK(!check(3, DownloadChecksum::Sha256, std::string(64, 'x')));
    cancel.store(true);
    CHECK(!check(3, DownloadChecksum::Sha256, sha256));
    cancel.store(false);
    CHECK(check(3, DownloadChecksum::Sha1, sha1));
    {
        const auto verified = check(3, DownloadChecksum::Sha256, sha256);
        CHECK(verified && error.empty());
        // A reader may open the cached file, a concurrent replacement may not.
        std::ifstream reader(existing, std::ios::binary);
        CHECK(reader.get() == 'a');
        const auto writer = CreateFileW(existing.c_str(), GENERIC_WRITE, FILE_SHARE_READ,
                                        nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (writer != INVALID_HANDLE_VALUE) CloseHandle(writer);
        CHECK(writer == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION);
    }
    CHECK(check(3, DownloadChecksum::Sha256, sha256));
    ResumableDownloadResult result;
    CHECK(!downloadResumableFile(L"", existing.wstring(), 3, sha1, &result, &error));
    CHECK(check(3, DownloadChecksum::Sha1, sha1));
    CHECK(writeSample(part));
    cancel.store(true);
    CHECK(!downloadResumableFile(L"", fresh.wstring(), 3, sha1, &result, &error, {}, {}, {}, &cancel));
    CHECK(!fs::exists(fresh) && fs::file_size(part) == 3);
    cancel.store(false);
    bool finalCheck = false;
    CHECK(!downloadResumableFile(L"", fresh.wstring(), 3, sha1, &result, &error,
        [&](std::uint64_t count) { finalCheck = count == 3; return false; }));
    CHECK(finalCheck && !fs::exists(fresh) && fs::file_size(part) == 3);
    CHECK(downloadResumableFile(L"", fresh.wstring(), 3, sha1, &result, &error));
    CHECK(result.bytes == 3 && result.sha1Hex == sha1 && !fs::exists(part));
    return 0;
}
