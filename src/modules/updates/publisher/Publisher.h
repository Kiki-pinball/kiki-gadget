#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::publisher {

using Bytes = std::vector<std::uint8_t>;

struct OptionalComponent {
    std::wstring payload;
    std::wstring url;
    std::string revision;
    std::vector<std::string> acceptedHashes;
};

struct AppOptions {
    std::wstring privateKey;
    std::wstring payload;
    std::wstring url;
    std::wstring output;
    std::wstring packageMetadata;
    std::wstring machinePackagePayload, machinePackageUrl;
    std::wstring installerPayload;
    std::wstring installerUrl;
    std::wstring vpxPackagePayload;
    std::wstring vpxPackageUrl;
    std::wstring developmentVpxPackagePayload;
    std::wstring developmentVpxPackageUrl;
    std::string version;
    std::string revision;
    std::string summary = "Kiki workbench update.";
    std::vector<std::string> acceptedHashes;
    OptionalComponent runtime;
    OptionalComponent plugin;
};

std::string utf8(std::wstring_view text);
std::string lower(std::string value);
bool hex(std::string_view value, size_t length);
std::string json(std::string_view value);
std::string base64(const Bytes &bytes);

bool readFile(const std::wstring &path, size_t maximum, Bytes *bytes,
              std::wstring *error);
bool writeNew(const std::wstring &path, const std::uint8_t *data, size_t size,
              std::wstring *error);
bool writeAtomic(const std::wstring &path, std::string_view bytes,
                 std::wstring *error);

bool keygen(const std::wstring &publicPath, const std::wstring &privatePath,
            std::wstring *error);
bool signPayload(const Bytes &privateBlob, std::string_view payload,
                 Bytes *publicBlob, Bytes *signature, std::wstring *error);
bool parseApp(int count, wchar_t **arguments, AppOptions *options,
              std::wstring *error);
bool publishSystem(const std::wstring &privateKey, const std::wstring &archive,
                   const std::wstring &metadata, const std::wstring &minimum,
                   const std::wstring &output, std::wstring *error);
bool publishApp(const AppOptions &options, std::wstring *error);
bool verify(bool systemRelease, const std::wstring &publicPath, const std::wstring &envelopePath,
            std::wstring *error);
void usage();

}  // namespace kiki::publisher
