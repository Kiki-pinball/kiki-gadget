#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include <optional>

namespace kiki::native::update {

struct File {
    std::string name;
    std::wstring url;
    std::uint64_t size = 0;
    std::string sha256;
    std::vector<std::string> fromSha256;
    std::wstring minimumGadgetVersion;
};

struct Component {
    std::string id;
    std::string revision;
    std::uint64_t runtimeAbi = 0;
    File file;
};

struct InstalledFile { std::string name, sha256; };

struct NativeBackend {
    std::string system, revision, manifestSha256;
    File archive;
};

struct Contract {
    std::vector<NativeBackend> nativeBackends;
    std::string minimumGadgetVersion;
    std::vector<InstalledFile> vpxPackageFiles;
    std::optional<File> machinePackage;
    std::string releaseVersion;
    std::string platform;
    std::string summary;
    std::string signingKeySha256;
    std::vector<Component> components;
    std::optional<File> installer;
    std::optional<File> vpxPackage;
    std::optional<File> developmentVpxPackage;
};

struct BoundLink {
    std::wstring requestUrl;
    std::string envelopeSha256;
};

// The link hash binds the exact downloaded envelope. The signature binds its
// decoded payload to an independently distributed CNG RSA public-key blob.
bool parseBoundLink(const std::wstring &text, BoundLink *link,
                    std::wstring *error = nullptr);
// Saved feeds may omit the envelope hash because the embedded publisher key
// authenticates each refreshed envelope. A hash fragment, when present, is
// still enforced as an exact one-shot binding.
bool parseSignedFeedLink(const std::wstring &text, BoundLink *link,
                         std::wstring *error = nullptr);
bool verifySignedContract(std::string_view envelope,
                          std::string_view expectedEnvelopeSha256,
                          const std::vector<std::uint8_t> &publisherPublicKey,
                          Contract *contract, std::wstring *error = nullptr);
// A refreshed stable feed has no preknown envelope hash. Its publisher
// signature is still required, including for the installer's size and hash.
bool verifySignedFeedContract(std::string_view envelope,
                              const std::vector<std::uint8_t> &publisherPublicKey,
                              Contract *contract, std::wstring *error = nullptr);

bool sha256Bytes(std::string_view bytes, std::string *hex,
                 std::wstring *error = nullptr);
enum class FileHashSharing { ReadOnly, ReadWrite };
bool sha256File(const std::wstring &path, std::string *hex,
                std::wstring *error = nullptr,
                FileHashSharing sharing = FileHashSharing::ReadOnly);

}  // namespace kiki::native::update
