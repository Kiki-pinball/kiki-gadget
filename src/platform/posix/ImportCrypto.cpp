#include "modules/game_import/encryption/Crypto.h"
#include "modules/game_import/package/PackageDetail.h"

#include <openssl/err.h>
#include <openssl/evp.h>

#include <array>
#include <climits>
#include <memory>

namespace kiki::native::crypto {
namespace {
thread_local long status;
thread_local int stage;
}

long lastStatus() { return status; }
int lastStage() { return stage; }

bool sha256(const std::vector<std::uint8_t> &input, std::vector<std::uint8_t> *output) {
    if (!output) return false;
    output->resize(32);
    if (EVP_Digest(input.data(), input.size(), output->data(), nullptr, EVP_sha256(), nullptr) == 1)
        return true;
    status = static_cast<long>(ERR_get_error());
    output->clear();
    return false;
}

bool pbkdf2Sha256(std::string_view password, const std::vector<std::uint8_t> &salt,
                  std::uint64_t iterations, std::size_t outputBytes,
                  std::vector<std::uint8_t> *output) {
    if (!output || password.size() > INT_MAX || salt.size() > INT_MAX ||
        !iterations || iterations > INT_MAX || !outputBytes || outputBytes > INT_MAX) return false;
    output->resize(outputBytes);
    if (PKCS5_PBKDF2_HMAC(password.data(), static_cast<int>(password.size()), salt.data(),
                          static_cast<int>(salt.size()), static_cast<int>(iterations),
                          EVP_sha256(), static_cast<int>(outputBytes), output->data()) == 1)
        return true;
    status = static_cast<long>(ERR_get_error());
    output->clear();
    return false;
}

bool aesXtsCrypt(const std::vector<std::uint8_t> &key, std::uint64_t firstSector,
                 std::size_t sectorBytes, const std::vector<std::uint8_t> &input,
                 bool encrypt, std::vector<std::uint8_t> *output) {
    if (!output || (key.size() != 32 && key.size() != 64) || sectorBytes < 16 ||
        sectorBytes > INT_MAX || sectorBytes % 16 || input.empty() || input.size() % sectorBytes)
        return false;
    stage = 1;
    const auto cipher = key.size() == 64 ? EVP_aes_256_xts() : EVP_aes_128_xts();
    std::unique_ptr<EVP_CIPHER_CTX, decltype(&EVP_CIPHER_CTX_free)> ctx(EVP_CIPHER_CTX_new(), EVP_CIPHER_CTX_free);
    if (!ctx) return false;
    stage = 2;
    output->resize(input.size());
    for (std::size_t at = 0; at < input.size(); at += sectorBytes) {
        std::array<unsigned char, 16> tweak{};
        auto sector = firstSector + at / sectorBytes;
        for (unsigned i = 0; i < 8; ++i) tweak[i] = static_cast<unsigned char>(sector >> (8 * i));
        int count = 0, tail = 0;
        std::array<unsigned char, EVP_MAX_BLOCK_LENGTH> final{};
        if (EVP_CipherInit_ex(ctx.get(), cipher, nullptr, key.data(), tweak.data(), encrypt) != 1 ||
            EVP_CipherUpdate(ctx.get(), output->data() + at, &count, input.data() + at,
                             static_cast<int>(sectorBytes)) != 1 ||
            count != static_cast<int>(sectorBytes) ||
            EVP_CipherFinal_ex(ctx.get(), final.data(), &tail) != 1 || tail) {
            status = static_cast<long>(ERR_get_error());
            output->clear();
            return false;
        }
    }
    stage = 4;
    return true;
}
} // namespace kiki::native::crypto

namespace kiki::native::package {
namespace {
// The index uses MD5 for its game record. The runtime uses SHA-256 for the
// same range. Stream both in one pass, as the Windows implementation does.
struct Digests {
    using Context = std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)>;
    Context sha{EVP_MD_CTX_new(), EVP_MD_CTX_free};
    Context md5{EVP_MD_CTX_new(), EVP_MD_CTX_free};

    bool start() {
        return sha && md5 && EVP_DigestInit_ex(sha.get(), EVP_sha256(), nullptr) == 1 &&
               EVP_DigestInit_ex(md5.get(), EVP_md5(), nullptr) == 1;
    }
    bool add(const void *data, std::size_t bytes) {
        return EVP_DigestUpdate(sha.get(), data, bytes) == 1 &&
               EVP_DigestUpdate(md5.get(), data, bytes) == 1;
    }
    bool finish(std::uint64_t size, FileDigests *result) {
        std::array<unsigned char, 32> hash{};
        if (EVP_DigestFinal_ex(sha.get(), hash.data(), nullptr) != 1) return false;
        auto hex = detail::hex(hash.data(), hash.size());
        if (EVP_DigestFinal_ex(md5.get(), hash.data(), nullptr) != 1) return false;
        *result = {size, std::move(hex), detail::hex(hash.data(), 16)};
        return true;
    }
};
} // namespace

bool hashBytes(const std::vector<std::uint8_t> &bytes, FileDigests *result, std::wstring *error) {
    Digests hashes;
    if (result && hashes.start() && hashes.add(bytes.data(), bytes.size()) && hashes.finish(bytes.size(), result))
        return true;
    detail::setError(error, L"Cannot hash the package bytes.");
    return false;
}

bool readBoundedFile(const std::wstring &path, std::uint64_t maximum,
                     std::vector<std::uint8_t> *bytes, std::wstring *error) {
    if (!bytes) return false;
    io::File file;
    if (file.open(path) && file.size() <= maximum && file.size() <= bytes->max_size()) {
        bytes->resize(static_cast<std::size_t>(file.size()));
        if (file.read(0, bytes->data(), bytes->size())) return true;
    }
    bytes->clear();
    detail::setError(error, L"The inspected file is unavailable or exceeds its size limit.");
    return false;
}

bool hashFile(const std::wstring &path, FileDigests *result, std::wstring *error) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(io::path(path), ec);
    if (ec) {
        detail::setError(error, L"Cannot read the file for verification.");
        return false;
    }
    return hashFileRange(path, 0, size, result, error);
}

bool hashFileRange(const std::wstring &path, std::uint64_t offset, std::uint64_t size,
                   FileDigests *result, std::wstring *error) {
    io::File file;
    Digests hashes;
    bool ok = result && file.open(path) && offset <= file.size() && size <= file.size() - offset &&
              hashes.start();
    std::vector<std::uint8_t> buffer(1024 * 1024);
    for (std::uint64_t at = 0; ok && at < size;) {
        const auto n = static_cast<std::size_t>(std::min<std::uint64_t>(size - at, buffer.size()));
        ok = file.read(offset + at, buffer.data(), n) && hashes.add(buffer.data(), n);
        at += n;
    }
    if (ok && hashes.finish(size, result)) return true;
    detail::setError(error, L"Cannot read and hash the package executable.");
    return false;
}
} // namespace kiki::native::package
