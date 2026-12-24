#pragma once

#include <string>
#include <string_view>
#ifdef _WIN32
#include "core/SignedUpdateContract.h"
#else
#include <openssl/evp.h>
#endif

namespace kiki::native::playfield_bundles {

inline bool playfieldDigest(std::string_view bytes, std::string *digest) {
#ifdef _WIN32
    return update::sha256Bytes(bytes, digest);
#else
    unsigned char hash[32];
    if (!EVP_Digest(bytes.data(), bytes.size(), hash, nullptr, EVP_sha256(), nullptr)) return false;
    constexpr char hex[] = "0123456789abcdef";
    digest->clear();
    for (auto byte : hash) {
        *digest += hex[byte >> 4];
        *digest += hex[byte & 15];
    }
    return true;
#endif
}

}  // namespace kiki::native::playfield_bundles
