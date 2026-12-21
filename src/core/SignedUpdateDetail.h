#pragma once

#include "SignedUpdateContract.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::update::detail {

void setError(std::wstring *out, const std::wstring &message);
bool isHex(std::string_view value, size_t length);
std::string lower(std::string value);
std::wstring wide(std::string_view text);
bool validHttpsUrl(const std::wstring &url);
std::wstring normalizedDownloadUrl(const std::wstring &url);
bool decodeBase64(std::string_view text, std::vector<std::uint8_t> *output);
bool sha256(const std::uint8_t *bytes, size_t size,
            std::array<std::uint8_t, 32> *digest, std::wstring *error);
bool parsePayload(std::string_view bytes, const std::string &keyFingerprint,
                  Contract *contract, std::wstring *error, bool systemRelease = false);
// The public app verifier never accepts a component-free Shared Library feed.
bool verifySystemFeed(std::string_view envelope, const std::vector<std::uint8_t> &publisherPublicKey,
                      Contract *contract, std::wstring *error);

}  // namespace kiki::native::update::detail
