#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "Publisher.h"

#include "../../../core/SignedUpdateContract.h"

#include <windows.h>
#include <bcrypt.h>

#include <array>
#include <iostream>

namespace kiki::publisher {
namespace {

bool exportKey(BCRYPT_KEY_HANDLE key, LPCWSTR type, Bytes *output) {
    ULONG size = 0;
    NTSTATUS status = BCryptExportKey(key, nullptr, type, nullptr, 0, &size, 0);
    if (status < 0 || !size) return false;
    output->assign(size, 0);
    status = BCryptExportKey(key, nullptr, type, output->data(), size, &size, 0);
    return status >= 0;
}

bool digestBytes(std::string_view bytes,
                 std::array<std::uint8_t, 32> *digest,
                 std::wstring *error) {
    std::string hash;
    if (!kiki::native::update::sha256Bytes(bytes, &hash, error)) return false;
    for (size_t index = 0; index < digest->size(); ++index)
        (*digest)[index] = static_cast<std::uint8_t>(
            std::stoul(hash.substr(index * 2, 2), nullptr, 16));
    return true;
}

}  // namespace

bool keygen(const std::wstring &publicPath, const std::wstring &privatePath,
            std::wstring *error) {
    if (_wcsicmp(publicPath.c_str(), privatePath.c_str()) == 0) {
        if (error) *error = L"Public and private key paths must differ.";
        return false;
    }
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_KEY_HANDLE key = nullptr;
    NTSTATUS status = BCryptOpenAlgorithmProvider(
        &algorithm, BCRYPT_RSA_ALGORITHM, nullptr, 0);
    if (status >= 0) status = BCryptGenerateKeyPair(algorithm, &key, 3072, 0);
    if (status >= 0) status = BCryptFinalizeKeyPair(key, 0);
    Bytes publicKey;
    Bytes privateKey;
    if (status >= 0 &&
        (!exportKey(key, BCRYPT_RSAPUBLIC_BLOB, &publicKey) ||
         !exportKey(key, BCRYPT_RSAFULLPRIVATE_BLOB, &privateKey)))
        status = static_cast<NTSTATUS>(0xC0000001L);
    if (key) BCryptDestroyKey(key);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) {
        if (error) *error = L"Windows CNG could not generate the publisher key.";
        return false;
    }
    if (!writeNew(privatePath, privateKey.data(), privateKey.size(), error))
        return false;
    if (!writeNew(publicPath, publicKey.data(), publicKey.size(), error)) {
        DeleteFileW(privatePath.c_str());
        return false;
    }
    std::string fingerprint;
    kiki::native::update::sha256Bytes(
        std::string_view(reinterpret_cast<const char *>(publicKey.data()),
                         publicKey.size()),
        &fingerprint, nullptr);
    std::wcout << L"Created 3072-bit RSA publisher identity.\n"
               << L"Public key:  " << publicPath << L"\n"
               << L"Private key: " << privatePath << L"\n"
               << L"Public-key SHA-256: "
               << std::wstring(fingerprint.begin(), fingerprint.end())
               << L"\nBack up the private key offline. Never distribute or upload it.\n";
    return true;
}

bool signPayload(const Bytes &privateBlob, std::string_view payload,
                 Bytes *publicBlob, Bytes *signature, std::wstring *error) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_KEY_HANDLE key = nullptr;
    NTSTATUS status = BCryptOpenAlgorithmProvider(
        &algorithm, BCRYPT_RSA_ALGORITHM, nullptr, 0);
    if (status >= 0)
        status = BCryptImportKeyPair(
            algorithm, nullptr, BCRYPT_RSAFULLPRIVATE_BLOB, &key,
            const_cast<PUCHAR>(privateBlob.data()),
            static_cast<ULONG>(privateBlob.size()), 0);
    if (status >= 0 && !exportKey(key, BCRYPT_RSAPUBLIC_BLOB, publicBlob))
        status = static_cast<NTSTATUS>(0xC0000001L);
    std::array<std::uint8_t, 32> digest{};
    if (status >= 0 && !digestBytes(payload, &digest, error))
        status = static_cast<NTSTATUS>(0xC0000001L);
    BCRYPT_PSS_PADDING_INFO padding{};
    padding.pszAlgId = BCRYPT_SHA256_ALGORITHM;
    padding.cbSalt = 32;
    ULONG signatureSize = 0;
    if (status >= 0)
        status = BCryptSignHash(key, &padding, digest.data(), digest.size(),
                                nullptr, 0, &signatureSize, BCRYPT_PAD_PSS);
    if (status >= 0) {
        signature->assign(signatureSize, 0);
        status = BCryptSignHash(key, &padding, digest.data(), digest.size(),
                                signature->data(), signatureSize,
                                &signatureSize, BCRYPT_PAD_PSS);
    }
    if (key) BCryptDestroyKey(key);
    if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    if (status < 0) {
        if (error && error->empty())
            *error = L"Windows CNG could not sign the update payload.";
        return false;
    }
    return true;
}

}  // namespace kiki::publisher
