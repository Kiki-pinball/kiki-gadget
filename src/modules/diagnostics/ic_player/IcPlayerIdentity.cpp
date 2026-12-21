#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "IcPlayerIdentity.h"

#include <windows.h>
#include <bcrypt.h>

#include <array>
#include <cstdint>
#include <cstdio>

namespace kiki::native::ic {
namespace {

constexpr std::uint32_t kLoginCodeCount = 1000000000u;
constexpr std::uint64_t kRandomValueCount =
    static_cast<std::uint64_t>(UINT32_MAX) + 1u;
constexpr std::uint32_t kUnbiasedRandomLimit = static_cast<std::uint32_t>(
    kRandomValueCount - (kRandomValueCount % kLoginCodeCount));

bool randomBytes(void *destination, ULONG size) {
    return BCryptGenRandom(
               nullptr, static_cast<PUCHAR>(destination), size,
               BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0;
}

}  // namespace

bool generateLocalIdentity(LocalIdentity *identity, std::wstring *error) {
    if (!identity) {
        if (error) *error = L"The generated identity has no destination.";
        return false;
    }

    std::array<std::uint8_t, 16> uuid{};
    std::uint32_t loginValue = 0;
    if (!randomBytes(uuid.data(), static_cast<ULONG>(uuid.size()))) {
        if (error) *error = L"Windows could not generate a random UUID.";
        return false;
    }
    do {
        if (!randomBytes(&loginValue, sizeof(loginValue))) {
            if (error)
                *error = L"Windows could not generate a random login code.";
            return false;
        }
    } while (loginValue >= kUnbiasedRandomLimit);
    loginValue %= kLoginCodeCount;

    uuid[6] = static_cast<std::uint8_t>((uuid[6] & 0x0fu) | 0x40u);
    uuid[8] = static_cast<std::uint8_t>((uuid[8] & 0x3fu) | 0x80u);

    char uuidText[37]{};
    std::snprintf(
        uuidText, sizeof(uuidText),
        "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-"
        "%02x%02x%02x%02x%02x%02x",
        static_cast<unsigned int>(uuid[0]),
        static_cast<unsigned int>(uuid[1]),
        static_cast<unsigned int>(uuid[2]),
        static_cast<unsigned int>(uuid[3]),
        static_cast<unsigned int>(uuid[4]),
        static_cast<unsigned int>(uuid[5]),
        static_cast<unsigned int>(uuid[6]),
        static_cast<unsigned int>(uuid[7]),
        static_cast<unsigned int>(uuid[8]),
        static_cast<unsigned int>(uuid[9]),
        static_cast<unsigned int>(uuid[10]),
        static_cast<unsigned int>(uuid[11]),
        static_cast<unsigned int>(uuid[12]),
        static_cast<unsigned int>(uuid[13]),
        static_cast<unsigned int>(uuid[14]),
        static_cast<unsigned int>(uuid[15]));
    char loginText[10]{};
    std::snprintf(loginText, sizeof(loginText), "%09u", loginValue);

    identity->userUuid = uuidText;
    identity->loginCode = loginText;
    if (error) error->clear();
    return true;
}

}  // namespace kiki::native::ic
