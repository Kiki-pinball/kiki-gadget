#define WIN32_LEAN_AND_MEAN
#include "Publisher.h"

#include "../../../core/SignedUpdateContract.h"
#include "../../../core/SignedUpdateDetail.h"
#include "../../../core/Json.h"

#include <windows.h>

#include <iostream>
#include <filesystem>

namespace kiki::publisher {
namespace {


bool optionalFileJson(const std::string &key, const std::string &name,
                      const std::wstring &path, const std::wstring &url,
                      size_t maximumBytes, std::string *record,
                      std::wstring *error) {
    if (path.empty()) return true;
    Bytes bytes;
    std::string hash;
    if (!readFile(path, maximumBytes, &bytes, error)) return false;
    if (bytes.empty()) {
        if (error) *error = L"The optional update file is empty: " + path;
        return false;
    }
    if (!kiki::native::update::sha256Bytes(
            std::string_view(reinterpret_cast<const char *>(bytes.data()), bytes.size()),
            &hash, error)) return false;
    *record = ",\"" + key + "\":{\"name\":\"" + name + "\",\"url\":\"" +
        json(utf8(url)) + "\",\"size\":" + std::to_string(bytes.size()) +
        ",\"sha256\":\"" + hash + "\"}";
    return true;
}

bool signRelease(const Bytes &privateBlob, const std::string &payload, const std::wstring &output,
                 const std::string &version, const std::string &payloadHash, bool systemRelease,
                 std::wstring *error) {
    Bytes publicBlob;
    Bytes signature;
    if (!signPayload(privateBlob, payload, &publicBlob, &signature, error))
        return false;
    std::string keyHash;
    if (!kiki::native::update::sha256Bytes(
            std::string_view(reinterpret_cast<const char *>(publicBlob.data()),
                             publicBlob.size()),
            &keyHash, error))
        return false;
    const Bytes payloadBytes(payload.begin(), payload.end());
    const std::string envelope =
        "{\"schema_version\":2,\"signature_algorithm\":\"rsa-pss-sha256\","
        "\"signing_key_sha256\":\"" + keyHash +
        "\",\"payload_base64\":\"" + base64(payloadBytes) +
        "\",\"signature_base64\":\"" + base64(signature) + "\"}";
    if (systemRelease) {
        kiki::native::update::Contract verified;
        if (!kiki::native::update::detail::verifySystemFeed(envelope, publicBlob, &verified, error) ||
            !writeNew(output, reinterpret_cast<const std::uint8_t *>(envelope.data()), envelope.size(), error))
            return false;
    } else if (!writeAtomic(output, envelope, error)) return false;
    std::string envelopeHash;
    kiki::native::update::sha256Bytes(envelope, &envelopeHash, nullptr);
    std::wcout << L"Created signed Kiki feed.\n"
               << L"Envelope: " << output << L"\n"
               << L"Release:  "
               << std::wstring(version.begin(), version.end())
               << L"\nPayload SHA-256: "
               << std::wstring(payloadHash.begin(), payloadHash.end())
               << L"\nEnvelope SHA-256: "
               << std::wstring(envelopeHash.begin(), envelopeHash.end())
               << L"\nPublic-key SHA-256: "
               << std::wstring(keyHash.begin(), keyHash.end()) << L"\n";
    return true;
}

}  // namespace

bool publishSystem(const std::wstring &privateKey, const std::wstring &archive,
                   const std::wstring &metadata, const std::wstring &minimum,
                   const std::wstring &output, std::wstring *error) {
    Bytes privateBlob, record;
    if (!readFile(privateKey, 64 * 1024, &privateBlob, error) ||
        !readFile(metadata, 32 * 1024, &record, error)) return false;
    kiki::native::json::Value backend;
    if (!kiki::native::json::parse(std::string(record.begin(), record.end()), &backend) ||
        !backend.isObject() || backend.object().size() != 4) {
        if (error) *error = L"Expected a single packaged system record.";
        return false;
    }
    const auto version = json(utf8(minimum));
    const std::string payload =
        "{\"schema_version\":1,\"delivery\":\"shared-library/1\",\"platform\":\"windows-x64\","
        "\"summary\":\"Shared Library system\",\"release_version\":\"" + version +
        "\",\"minimum_gadget_version\":\"" + version + "\",\"native_backends\":[" +
        kiki::native::json::encode(backend, 0) + "]}";
    kiki::native::update::Contract verified;
    if (!kiki::native::update::detail::parsePayload(payload, std::string(64, '0'), &verified, error, true))
        return false;
    const auto &file = verified.nativeBackends.front().archive;
    constexpr std::wstring_view prefix = L"https://", route = L"/v1/files/", content = L"/content";
    const auto start = file.url.find(L'/', prefix.size());
    const auto suffix = file.url.rfind(content);
    const auto id = start + route.size();
    if (start == std::wstring::npos || file.url.compare(start, route.size(), route) != 0 ||
        suffix == std::wstring::npos || suffix + content.size() != file.url.size() ||
        suffix <= id || suffix - id > 255 ||
        file.url.find_first_not_of(L"abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-", id) != suffix) {
        if (error) *error = L"Expected an authenticated Shared Library archive URL.";
        return false;
    }
    std::error_code ec;
    std::string hash;
    if (std::filesystem::file_size(archive, ec) != file.size || ec ||
        !kiki::native::update::sha256File(archive, &hash, error) || hash != file.sha256) {
        if (error) *error = L"The system archive differs from its package record.";
        return false;
    }
    return signRelease(privateBlob, payload, output, version, hash, true, error);
}

bool publishApp(const AppOptions &options, std::wstring *error) {
    Bytes privateBlob;
    if (!readFile(options.privateKey, 64 * 1024, &privateBlob, error))
        return false;
    LARGE_INTEGER payloadSize{};
    HANDLE payloadFile = CreateFileW(options.payload.c_str(), GENERIC_READ,
                                     FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                     FILE_ATTRIBUTE_NORMAL, nullptr);
    if (payloadFile == INVALID_HANDLE_VALUE ||
        !GetFileSizeEx(payloadFile, &payloadSize) || payloadSize.QuadPart <= 0) {
        if (payloadFile != INVALID_HANDLE_VALUE) CloseHandle(payloadFile);
        if (error) *error = L"Cannot inspect the kiki-gadget.exe payload.";
        return false;
    }
    CloseHandle(payloadFile);
    std::string payloadHash;
    if (!kiki::native::update::sha256File(options.payload, &payloadHash, error))
        return false;
    std::string accepted;
    for (size_t index = 0; index < options.acceptedHashes.size(); ++index) {
        if (index) accepted += ',';
        accepted += "\"" + options.acceptedHashes[index] + "\"";
    }
    std::string components =
        "{\"id\":\"kiki-gadget\",\"revision\":\"" + options.revision +
        "\",\"files\":[{\"name\":\"kiki-gadget.exe\",\"url\":\"" +
        json(utf8(options.url)) + "\",\"size\":" +
        std::to_string(payloadSize.QuadPart) + ",\"sha256\":\"" +
        payloadHash + "\",\"from_sha256\":[" + accepted + "]}]}";
    if (!options.runtime.payload.empty() || !options.plugin.payload.empty()) {
        if (error) *error = L"Supply the matched machine package for this edition.";
        return false;
    }
    std::string installer, vpxPackage, developmentVpxPackage, machinePackage;
    if (!optionalFileJson("installer", "Kiki-Gadget-Setup.exe",
                          options.installerPayload, options.installerUrl,
                          512ULL * 1024 * 1024, &installer, error) ||
        !optionalFileJson("vpx_package", "kiki-vpx-support.zip",
                          options.vpxPackagePayload, options.vpxPackageUrl,
                          256ULL * 1024 * 1024, &vpxPackage, error) ||
        !optionalFileJson("development_vpx_package", "kiki-vpx-support.zip",
                          options.developmentVpxPackagePayload, options.developmentVpxPackageUrl,
                          256ULL * 1024 * 1024, &developmentVpxPackage, error))
        return false;
    if (!optionalFileJson("machine_package", "kiki-vpx-support.zip", options.machinePackagePayload,
            options.machinePackageUrl, 256ULL * 1024 * 1024, &machinePackage, error)) return false;
    std::string metadata;
    if (!options.packageMetadata.empty()) {
        Bytes bytes;
        if (!readFile(options.packageMetadata, 64*1024, &bytes, error)) return false;
        const std::string source(bytes.begin(), bytes.end());
        kiki::native::json::Value document;
        if (!kiki::native::json::parse(source, &document, nullptr) || !document.isObject()) {
            if (error) *error = L"Package metadata must be a JSON object.";
            return false;
        }
        // Only these fields are copied, never arbitrary feed components.
        for (const auto *name : {"minimum_gadget_version", "vpx_package_files", "channel", "systems", "native_backends"})
            if (const auto *value = document.find(name)) metadata += ",\"" + std::string(name) + "\":" + kiki::native::json::encode(*value, 0);
    }
    const std::string payload =
        "{\"schema_version\":1,\"release_version\":\"" +
        json(options.version) +
        "\",\"platform\":\"windows-x64\",\"summary\":\"" +
        json(options.summary) + "\",\"components\":[" + components + "]" + installer + vpxPackage + developmentVpxPackage + machinePackage + metadata + "}";

    kiki::native::update::Contract verified;
    if (!kiki::native::update::detail::parsePayload(payload, std::string(64, '0'), &verified, error)) return false;
    return signRelease(privateBlob, payload, options.output, options.version, payloadHash, false, error);
}

}  // namespace kiki::publisher
