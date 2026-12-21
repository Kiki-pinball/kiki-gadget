#include "SignedUpdateDetail.h"
#include <kiki_host_catalog.h>

#include "Json.h"
#include "ProductEdition.h"
#include "modules/updates/policy/ReleaseVersion.h"

#include <algorithm>
#include <cctype>
#include <set>
#include <utility>

namespace kiki::native::update::detail {
namespace {

constexpr std::uint64_t kMaximumFileBytes = 512ULL * 1024 * 1024;
constexpr std::uint64_t kMaximumTotalBytes = 1024ULL * 1024 * 1024;

bool requiredString(const json::Value &object, std::string_view key,
                    std::string *output, size_t maximum,
                    std::wstring *error) {
    const json::Value *value = object.find(key);
    if (!value || !value->isString() || value->string().empty() ||
        value->string().size() > maximum) {
        setError(error, L"The update contract has an invalid " + wide(key) +
                            L" field.");
        return false;
    }
    *output = value->string();
    return true;
}

constexpr unsigned kRequiredRuntimeAbi = KIKI_HOST_ABI;

std::string expectedName(const std::string &component) {
    if (component == "kiki-runtime") return kiki::product::runtime;
    if (component == "vpx-plugin") return kiki::product::edition.plugin;
    if (component == "kiki-gadget") return kiki::product::edition.application;
    return {};
}

bool parseComponent(const json::Value &record, Component *component,
                    std::wstring *error) {
    if (!record.isObject()) {
        setError(error, L"An update component is not an object.");
        return false;
    }
    if (!requiredString(record, "id", &component->id, 64, error) ||
        !requiredString(record, "revision", &component->revision, 64, error))
        return false;
    component->revision = lower(component->revision);
    if (expectedName(component->id).empty() || !isHex(component->revision, 40)) {
        setError(error, L"An update component identifier or revision is invalid.");
        return false;
    }
    if (component->id == "kiki-runtime") {
        const json::Value *abi = record.find("runtime_abi");
        if (!abi || !abi->unsignedInteger(&component->runtimeAbi) ||
            component->runtimeAbi != kRequiredRuntimeAbi) {
            setError(error, L"The runtime update does not use ABI " +
                                std::to_wstring(kRequiredRuntimeAbi) + L".");
            return false;
        }
    }
    const json::Value *files = record.find("files");
    if (!files || !files->isArray() || files->array().size() != 1 ||
        !files->array().front().isObject()) {
        setError(error, L"Each component must contain exactly one file.");
        return false;
    }
    const json::Value &file = files->array().front();
    std::string url;
    if (!requiredString(file, "name", &component->file.name, 128, error) ||
        !requiredString(file, "url", &url, 8192, error))
        return false;
    component->file.url = normalizedDownloadUrl(wide(url));
    const json::Value *size = file.find("size");
    std::string digest;
    if (!size || !size->unsignedInteger(&component->file.size) ||
        component->file.size == 0 || component->file.size > kMaximumFileBytes ||
        !requiredString(file, "sha256", &digest, 64, error)) {
        setError(error, L"An update file size or digest is invalid.");
        return false;
    }
    component->file.sha256 = lower(digest);
    if (component->file.name != expectedName(component->id) ||
        !validHttpsUrl(component->file.url) ||
        !isHex(component->file.sha256, 64)) {
        setError(error, L"The " + wide(component->id) +
                            L" file record is invalid.");
        return false;
    }
    const json::Value *from = file.find("from_sha256");
    // Legacy feeds may include predecessor history for older readers.
    if (!from) return true;
    if (!from->isArray()) {
        setError(error, L"An installed-hash list is invalid.");
        return false;
    }
    std::set<std::string> seenHashes;
    for (const json::Value &accepted : from->array()) {
        if (!accepted.isString()) {
            setError(error, L"An installed-hash entry is invalid.");
            return false;
        }
        std::string acceptedHash = lower(accepted.string());
        if (!isHex(acceptedHash, 64) ||
            !seenHashes.insert(acceptedHash).second) {
            setError(error, L"An installed-hash list is invalid.");
            return false;
        }
        component->file.fromSha256.push_back(std::move(acceptedHash));
    }
    return true;
}

bool parseOptionalFile(const json::Value &root, const char *key,
                       const char *expectedFileName, std::uint64_t maximumBytes,
                       std::optional<File> *output, std::wstring *error) {
    if (const auto *record = root.find(key)) {
        File file;
        std::string url, digest;
        const auto *size = record->find("size");
        if (!record->isObject() || !requiredString(*record, "name", &file.name, 128, error) ||
            !requiredString(*record, "url", &url, 8192, error) ||
            !requiredString(*record, "sha256", &digest, 64, error) ||
            !size || !size->unsignedInteger(&file.size) || !file.size || file.size > maximumBytes) {
            setError(error, L"The signed " + wide(key) + L" record is invalid.");
            return false;
        }
        file.url = normalizedDownloadUrl(wide(url));
        file.sha256 = lower(digest);
        if (file.name != expectedFileName || !validHttpsUrl(file.url) || !isHex(file.sha256, 64)) {
            setError(error, L"The signed " + wide(key) + L" name, URL, or digest is invalid.");
            return false;
        }
        *output = std::move(file);
    }
    return true;
}

}  // namespace

bool parsePayload(std::string_view bytes, const std::string &keyFingerprint,
                  Contract *contract, std::wstring *error, bool systemRelease) {
    json::Value root;
    std::string parseError;
    if (!json::parse(bytes, &root, &parseError) || !root.isObject()) {
        setError(error, L"The signed payload is not valid JSON: " +
                            wide(parseError));
        return false;
    }
    std::int64_t schema = 0;
    const json::Value *schemaValue = root.find("schema_version");
    if (!schemaValue || !schemaValue->integer(&schema) || schema != 1) {
        setError(error, L"The signed update payload schema is not supported.");
        return false;
    }
    Contract parsed;
    parsed.signingKeySha256 = keyFingerprint;
    if (!requiredString(root, "release_version", &parsed.releaseVersion, 32,
                        error) ||
        !requiredString(root, "platform", &parsed.platform, 64, error) ||
        !requiredString(root, "summary", &parsed.summary, 2000, error))
        return false;
    if (parsed.platform != "windows-x64") {
        setError(error, L"The signed update is not for windows-x64.");
        return false;
    }
    if (!update_policy::validReleaseVersion(parsed.releaseVersion)) {
        setError(error, L"The release version is invalid.");
        return false;
    }

    const json::Value *components = root.find("components");
    const auto *delivery = root.find("delivery");
    if (systemRelease) {
        // Exactly the four common fields, delivery, minimum and one backend.
        if (!delivery || !delivery->isString() || delivery->string() != "shared-library/1" ||
            root.object().size() != 7 || components || !root.find("minimum_gadget_version") ||
            !root.find("native_backends")) {
            setError(error, L"Invalid Shared Library system release.");
            return false;
        }
    } else if (delivery || !components || !components->isArray() || components->array().empty()) {
        setError(error, L"The update contract contains no components.");
        return false;
    }
    std::set<std::string> seenComponents;
    std::uint64_t totalSize = 0;
    const json::Value::Array noComponents;
    for (const auto &record : components ? components->array() : noComponents) {
        Component component;
        if (!parseComponent(record, &component, error)) return false;
        if (!seenComponents.insert(component.id).second) {
            setError(error, L"An update component identifier or revision is invalid.");
            return false;
        }
        if (totalSize > kMaximumTotalBytes - component.file.size) {
            setError(error, L"The update payload is too large.");
            return false;
        }
        totalSize += component.file.size;
        parsed.components.push_back(std::move(component));
    }
    if (!parseOptionalFile(root, "installer", "Kiki-Gadget-Setup.exe",
                           kMaximumFileBytes, &parsed.installer, error) ||
        !parseOptionalFile(root, "vpx_package", "kiki-vpx-support.zip",
                           256ULL * 1024 * 1024, &parsed.vpxPackage, error) ||
        !parseOptionalFile(root, "development_vpx_package", "kiki-vpx-support.zip",
                           256ULL * 1024 * 1024, &parsed.developmentVpxPackage, error))
        return false;
    if (!parseOptionalFile(root, "machine_package", "kiki-vpx-support.zip",
                           256ULL * 1024 * 1024, &parsed.machinePackage, error)) return false;
    if (const auto *minimum = root.find("minimum_gadget_version")) {
        if (!minimum->isString() || minimum->string().size() > 32 ||
            !update_policy::validReleaseVersion(minimum->string())) {
            setError(error, L"The minimum Gadget version is invalid."); return false;
        }
        parsed.minimumGadgetVersion = minimum->string();
    }
    if (const auto *files = root.find("vpx_package_files")) {
        if (!files->isArray() || files->array().empty() || files->array().size() > 256) {
            setError(error, L"The package file list is invalid."); return false;
        }
        std::set<std::string> names;
        for (const auto &entry : files->array()) {
            InstalledFile file;
            if (!requiredString(entry, "name", &file.name, 260, error) ||
                !requiredString(entry, "sha256", &file.sha256, 64, error)) return false;
            file.name = lower(file.name); file.sha256 = lower(file.sha256);
            if (file.name.front() == '/' || file.name.find("..") != std::string::npos ||
                file.name.find_first_of("\\:\r\n") != std::string::npos ||
                !isHex(file.sha256, 64) || !names.insert(file.name).second) {
                setError(error, L"The package file identity is invalid."); return false;
            }
            parsed.vpxPackageFiles.push_back(std::move(file));
        }
    }
    const auto *channel = root.find("channel");
    const auto *systems = root.find("systems");
    if (systemRelease || root.find("native_backends") || !channel || !channel->isString() ||
        channel->string() != kiki::product::edition.channel || !systems || !systems->isArray() ||
        systems->array().size() != 1 || !systems->array().front().isString() ||
        systems->array().front().string() != "spike2" ||
        seenComponents.size() != 1 || !seenComponents.count("kiki-gadget") ||
        !parsed.machinePackage || parsed.vpxPackage || parsed.developmentVpxPackage ||
        parsed.installer || parsed.minimumGadgetVersion.empty()) {
        setError(error, L"This feed does not match the installed Kiki desktop channel.");
        return false;
    }
    *contract = std::move(parsed);
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::update::detail
