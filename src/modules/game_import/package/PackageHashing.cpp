#include "PackageDetail.h"

#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <limits>

namespace kiki::native::package {
namespace {

struct Hash {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    std::vector<std::uint8_t> output;

    ~Hash() {
        if (hash) BCryptDestroyHash(hash);
        if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    }

    bool open(const wchar_t *name, size_t outputBytes) {
        NTSTATUS status = BCryptOpenAlgorithmProvider(&algorithm, name, nullptr, 0);
        if (status >= 0)
            status = BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0);
        output.resize(outputBytes);
        return status >= 0;
    }

    bool add(const std::uint8_t *bytes, size_t count) {
        return count <= std::numeric_limits<ULONG>::max() &&
               BCryptHashData(hash, const_cast<PUCHAR>(bytes),
                              static_cast<ULONG>(count), 0) >= 0;
    }

    bool finish() {
        return BCryptFinishHash(hash, output.data(),
                                static_cast<ULONG>(output.size()), 0) >= 0;
    }
};

struct HashSet {
    Hash sha256;
    Hash md5;

    bool open() {
        return sha256.open(BCRYPT_SHA256_ALGORITHM, 32) &&
               md5.open(BCRYPT_MD5_ALGORITHM, 16);
    }

    bool add(const std::uint8_t *bytes, size_t count) {
        return sha256.add(bytes, count) && md5.add(bytes, count);
    }

    bool finish(std::uint64_t size, FileDigests *digests) {
        if (!sha256.finish() || !md5.finish()) return false;
        digests->size = size;
        digests->sha256 = detail::hex(sha256.output.data(), sha256.output.size());
        digests->md5 = detail::hex(md5.output.data(), md5.output.size());
        return true;
    }
};

}  // namespace

namespace detail {

bool hashOpenFile(HANDLE file, FileDigests *digests, std::wstring *error) {
    HashSet hashes;
    if (!hashes.open()) {
        setError(error, L"Windows CNG could not initialize package hashes.");
        return false;
    }
    LARGE_INTEGER start{};
    if (!SetFilePointerEx(file, start, nullptr, FILE_BEGIN)) return false;
    std::array<std::uint8_t, 1024 * 1024> buffer{};
    std::uint64_t total = 0;
    for (;;) {
        DWORD got = 0;
        if (!ReadFile(file, buffer.data(), static_cast<DWORD>(buffer.size()),
                      &got, nullptr)) {
            setError(error, L"Cannot hash inspected file.");
            return false;
        }
        if (!got) break;
        if (!hashes.add(buffer.data(), got)) {
            setError(error, L"Windows CNG could not update package hashes.");
            return false;
        }
        total += got;
    }
    if (!hashes.finish(total, digests)) {
        setError(error, L"Windows CNG could not finish package hashes.");
        return false;
    }
    return true;
}

bool hashFileRangeOnHandle(HANDLE file, std::uint64_t offset,
                           std::uint64_t size, FileDigests *digests,
                           std::wstring *error) {
    LARGE_INTEGER position{};
    position.QuadPart = static_cast<LONGLONG>(offset);
    HashSet hashes;
    bool ok = SetFilePointerEx(file, position, nullptr, FILE_BEGIN) &&
              hashes.open();
    std::array<std::uint8_t, 1024 * 1024> buffer{};
    std::uint64_t left = size;
    while (ok && left) {
        const DWORD wanted = static_cast<DWORD>(
            std::min<std::uint64_t>(left, buffer.size()));
        DWORD got = 0;
        ok = ReadFile(file, buffer.data(), wanted, &got, nullptr) &&
             got == wanted && hashes.add(buffer.data(), got);
        left -= ok ? got : 0;
    }
    if (!ok || !hashes.finish(size, digests)) {
        setError(error, L"The package payload could not be hashed.");
        return false;
    }
    return true;
}

}  // namespace detail

bool hashBytes(const std::vector<std::uint8_t> &bytes, FileDigests *digests,
               std::wstring *error) {
    if (!digests) return false;
    *digests = {};
    HashSet hashes;
    if (!hashes.open() || !hashes.add(bytes.data(), bytes.size()) ||
        !hashes.finish(bytes.size(), digests)) {
        detail::setError(error, L"Windows CNG could not hash package bytes.");
        return false;
    }
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::package
