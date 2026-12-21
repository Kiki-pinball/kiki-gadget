#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "SignedUpdateDetail.h"

#include "Json.h"

#include <windows.h>
#include <bcrypt.h>

#include <array>

namespace kiki::native::update {

bool verifySignedFeedContract(std::string_view envelope,
                              const std::vector<std::uint8_t> &publisherPublicKey,
                              Contract *contract, std::wstring *error) {
    if (envelope.empty() || envelope.size() > 128 * 1024) {
        detail::setError(error, L"The signed update feed is empty or too large.");
        return false;
    }
    std::string envelopeHash;
    return sha256Bytes(envelope, &envelopeHash, error) &&
           verifySignedContract(envelope, envelopeHash, publisherPublicKey,
                                contract, error);
}

static bool verifyEnvelope(bool systemRelease, std::string_view envelope,
                          std::string_view expectedEnvelopeSha256,
                          const std::vector<std::uint8_t> &publisherPublicKey,
                          Contract *contract, std::wstring *error) {
    if (!contract || envelope.empty() || envelope.size() > 128 * 1024 ||
        publisherPublicKey.empty() ||
        !detail::isHex(expectedEnvelopeSha256, 64)) {
        detail::setError(error,
                         L"The signed update inputs are incomplete or invalid.");
        return false;
    }
    *contract = {};
    std::string envelopeHash;
    if (!sha256Bytes(envelope, &envelopeHash, error)) return false;
    if (envelopeHash != detail::lower(std::string(expectedEnvelopeSha256))) {
        detail::setError(
            error,
            L"The downloaded contract does not match the SHA-256 in the link.");
        return false;
    }
    json::Value root;
    std::string parseError;
    if (!json::parse(envelope, &root, &parseError) || !root.isObject()) {
        detail::setError(error, L"The signed update envelope is invalid JSON: " +
                                    detail::wide(parseError));
        return false;
    }
    std::int64_t schema = 0;
    const json::Value *schemaValue = root.find("schema_version");
    const json::Value *algorithm = root.find("signature_algorithm");
    const json::Value *keyHash = root.find("signing_key_sha256");
    const json::Value *payloadText = root.find("payload_base64");
    const json::Value *signatureText = root.find("signature_base64");
    if (!schemaValue || !schemaValue->integer(&schema) || schema != 2 ||
        !algorithm || !algorithm->isString() ||
        algorithm->string() != "rsa-pss-sha256" || !keyHash ||
        !keyHash->isString() || !detail::isHex(keyHash->string(), 64) ||
        !payloadText || !payloadText->isString() || !signatureText ||
        !signatureText->isString()) {
        detail::setError(error, L"The signed update envelope schema is invalid.");
        return false;
    }
    std::string actualKeyHash;
    if (!sha256Bytes(std::string_view(
                         reinterpret_cast<const char *>(publisherPublicKey.data()),
                         publisherPublicKey.size()),
                     &actualKeyHash, error))
        return false;
    if (actualKeyHash != detail::lower(keyHash->string())) {
        detail::setError(error,
                         L"The update names a different publisher signing key.");
        return false;
    }
    std::vector<std::uint8_t> payload;
    std::vector<std::uint8_t> signature;
    if (!detail::decodeBase64(payloadText->string(), &payload) ||
        payload.empty() ||
        !detail::decodeBase64(signatureText->string(), &signature) ||
        signature.empty()) {
        detail::setError(
            error,
            L"The signed update payload or signature is not valid base64.");
        return false;
    }
    std::array<std::uint8_t, 32> payloadHash{};
    if (!detail::sha256(payload.data(), payload.size(), &payloadHash, error))
        return false;

    BCRYPT_ALG_HANDLE rsa = nullptr;
    BCRYPT_KEY_HANDLE key = nullptr;
    NTSTATUS status = BCryptOpenAlgorithmProvider(
        &rsa, BCRYPT_RSA_ALGORITHM, nullptr, 0);
    if (status >= 0)
        status = BCryptImportKeyPair(
            rsa, nullptr, BCRYPT_RSAPUBLIC_BLOB, &key,
            const_cast<PUCHAR>(publisherPublicKey.data()),
            static_cast<ULONG>(publisherPublicKey.size()), 0);
    BCRYPT_PSS_PADDING_INFO padding{};
    padding.pszAlgId = BCRYPT_SHA256_ALGORITHM;
    padding.cbSalt = 32;
    if (status >= 0)
        status = BCryptVerifySignature(
            key, &padding, payloadHash.data(), payloadHash.size(),
            signature.data(), static_cast<ULONG>(signature.size()),
            BCRYPT_PAD_PSS);
    if (key) BCryptDestroyKey(key);
    if (rsa) BCryptCloseAlgorithmProvider(rsa, 0);
    if (status < 0) {
        detail::setError(error,
                         L"The update contract publisher signature is invalid.");
        return false;
    }
    const std::string_view payloadView(
        reinterpret_cast<const char *>(payload.data()), payload.size());
    return detail::parsePayload(payloadView, actualKeyHash, contract, error, systemRelease);
}

bool verifySignedContract(std::string_view envelope, std::string_view expectedEnvelopeSha256,
                          const std::vector<std::uint8_t> &publisherPublicKey,
                          Contract *contract, std::wstring *error) {
    return verifyEnvelope(false, envelope, expectedEnvelopeSha256, publisherPublicKey, contract, error);
}

bool detail::verifySystemFeed(std::string_view envelope,
                              const std::vector<std::uint8_t> &publisherPublicKey,
                              Contract *contract, std::wstring *error) {
    std::string digest;
    return !envelope.empty() && envelope.size() <= 128 * 1024 &&
           sha256Bytes(envelope, &digest, error) &&
           verifyEnvelope(true, envelope, digest, publisherPublicKey, contract, error);
}

}  // namespace kiki::native::update
