#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "Crypto.h"

#include <windows.h>
#include <bcrypt.h>

#include <array>
#include <limits>

namespace kiki::native::crypto {
namespace {
thread_local NTSTATUS gLastStatus = 0;
thread_local int gLastStage = 0;
}

long lastStatus() { return static_cast<long>(gLastStatus); }
int lastStage() { return gLastStage; }

bool sha256(const std::vector<std::uint8_t> &input,
            std::vector<std::uint8_t> *output) {
    if (!output || input.size() > std::numeric_limits<ULONG>::max()) return false;
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    NTSTATUS status = BCryptOpenAlgorithmProvider(
        &algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0);
    if (status >= 0)
        status = BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0);
    if (status >= 0 && !input.empty())
        status = BCryptHashData(hash, const_cast<PUCHAR>(input.data()),
                                static_cast<ULONG>(input.size()), 0);
    output->assign(32, 0);
    if (status >= 0)
        status = BCryptFinishHash(hash, output->data(), output->size(), 0);
    if (hash) BCryptDestroyHash(hash);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status >= 0) return true;
    output->clear();
    gLastStatus = status;
    return false;
}

bool pbkdf2Sha256(std::string_view password,
                  const std::vector<std::uint8_t> &salt,
                  std::uint64_t iterations, size_t outputBytes,
                  std::vector<std::uint8_t> *output) {
    if (!output || password.size() > std::numeric_limits<ULONG>::max() ||
        salt.size() > std::numeric_limits<ULONG>::max() || !iterations ||
        !outputBytes || outputBytes > std::numeric_limits<ULONG>::max())
        return false;
    output->assign(outputBytes, 0);
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    NTSTATUS status = BCryptOpenAlgorithmProvider(
        &algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG);
    if (status >= 0)
        status = BCryptDeriveKeyPBKDF2(
        algorithm,
        reinterpret_cast<PUCHAR>(const_cast<char *>(password.data())),
        static_cast<ULONG>(password.size()),
        const_cast<PUCHAR>(salt.data()), static_cast<ULONG>(salt.size()),
        iterations, output->data(), static_cast<ULONG>(output->size()), 0);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status >= 0) return true;
    gLastStatus = status;
    output->clear();
    return false;
}

bool aesXtsCrypt(const std::vector<std::uint8_t> &key,
                 std::uint64_t firstSector, size_t sectorBytes,
                 const std::vector<std::uint8_t> &input, bool encrypt,
                 std::vector<std::uint8_t> *output) {
    if (!output || (key.size() != 32 && key.size() != 64) ||
        sectorBytes < 16 || sectorBytes % 16 || input.empty() ||
        input.size() % sectorBytes ||
        input.size() > std::numeric_limits<ULONG>::max())
        return false;
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_KEY_HANDLE keyHandle = nullptr;
    NTSTATUS status = BCryptOpenAlgorithmProvider(
        &algorithm, L"XTS-AES", nullptr, 0);
    gLastStage = 1;
    if (status >= 0)
        status = BCryptGenerateSymmetricKey(
        algorithm, &keyHandle, nullptr, 0,
        const_cast<PUCHAR>(key.data()), static_cast<ULONG>(key.size()), 0);
    if (status >= 0) gLastStage = 2;
    if (status < 0) {
        gLastStatus = status;
        if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
        return false;
    }
    const DWORD dataUnitBytes = static_cast<DWORD>(sectorBytes);
    status = BCryptSetProperty(
        keyHandle, BCRYPT_MESSAGE_BLOCK_LENGTH,
        reinterpret_cast<PUCHAR>(const_cast<DWORD *>(&dataUnitBytes)),
        sizeof(dataUnitBytes), 0);
    if (status >= 0) gLastStage = 3;
    output->assign(input.size(), 0);
    for (size_t offset = 0; status >= 0 && offset < input.size();
         offset += sectorBytes) {
        const std::uint64_t sector = firstSector + offset / sectorBytes;
        std::array<std::uint8_t, 16> tweak{};
        for (unsigned index = 0; index < 8; ++index)
            tweak[index] = static_cast<std::uint8_t>(sector >> (index * 8));
        ULONG written = 0;
        status = encrypt
            ? BCryptEncrypt(keyHandle,
                  const_cast<PUCHAR>(input.data() + offset),
                  static_cast<ULONG>(sectorBytes), nullptr, tweak.data(),
                  8, output->data() + offset,
                  static_cast<ULONG>(sectorBytes), &written, 0)
            : BCryptDecrypt(keyHandle,
                  const_cast<PUCHAR>(input.data() + offset),
                  static_cast<ULONG>(sectorBytes), nullptr, tweak.data(),
                  8, output->data() + offset,
                  static_cast<ULONG>(sectorBytes), &written, 0);
        if (status >= 0) gLastStage = 4;
        if (status >= 0 && written != sectorBytes)
            status = static_cast<NTSTATUS>(0xC0000001L);
    }
    BCryptDestroyKey(keyHandle);
    BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status >= 0) return true;
    gLastStatus = status;
    output->clear();
    return false;
}

}  // namespace kiki::native::crypto
