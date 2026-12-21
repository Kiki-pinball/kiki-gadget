#pragma once

#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

namespace kiki::native::imagetools {

// The game identity read from an un-extracted image's versioned
// /spk/index .sidx (the same rule extracted-root inspection applies).
struct ImageIdentity {
    std::string gameId;       // e.g. "venom_le"
    std::string version;      // dotted, e.g. "0.85.0"
    std::string versionSlug;  // underscored, e.g. "0_85_0"
};

bool detectPlatform(const std::wstring &imagePath, std::string *platform,
                    std::wstring *error = nullptr);
// Reads the game identity before extraction. Plaintext Spike 1/2 ext images
// need no key; an optional protected format requires the explicit key in
// keyPath (pass an empty keyPath to accept plaintext images only).
bool readImageIdentity(const std::wstring &imagePath,
                       const std::wstring &keyPath,
                       ImageIdentity *identity,
                       std::wstring *error = nullptr);
bool list(const std::wstring &imagePath, unsigned partition,
          const std::string &guestPath, bool recursive,
          std::wstring *output, std::wstring *error = nullptr);
bool cat(const std::wstring &imagePath, unsigned partition,
         const std::string &guestPath, void *outputHandle,
         std::uint64_t *bytes, std::wstring *error = nullptr);
bool dump(const std::wstring &imagePath, unsigned partition,
          const std::string &guestPath, const std::wstring &destination,
          std::uint64_t *files, std::uint64_t *bytes,
          std::wstring *error = nullptr);
bool sidx(const std::wstring &imagePath, std::wstring *output,
          std::wstring *error = nullptr);
bool sidxFile(const std::wstring &path, std::wstring *output,
              std::wstring *error = nullptr);
bool verify(const std::wstring &imagePath, std::uint64_t maximumFiles,
            std::wstring *output, std::uint64_t *bad,
            std::wstring *error = nullptr);
bool readGameFileHead(const std::wstring &imagePath,
                      const std::string &fileName, size_t maximumBytes,
                      std::vector<std::uint8_t> *bytes,
                      std::wstring *error = nullptr);

}  // namespace kiki::native::imagetools
