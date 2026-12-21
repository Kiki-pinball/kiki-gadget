#include "PackageDetail.h"
#include "../images/CardSupport.h"

#include <algorithm>
#include <array>
#include <functional>

namespace kiki::native::package {

namespace {

using ElfReadAt = std::function<bool(std::uint64_t offset, void *output,
                                     size_t bytes, std::wstring *error)>;

// The ELF header and PT_INTERP decide the platform. Every read is bounded by
// fileSize before it is made.
bool parseElfIdentity(const ElfReadAt &readAt, std::uint64_t fileSize,
                      ElfIdentity *identity, std::wstring *error,
                      ElfSource source = ElfSource::Prepared) {
    std::array<std::uint8_t, 64> header{};
    if (fileSize < 52 || !readAt(0, header.data(), 52, error)) {
        if (error && error->empty())
            *error = L"The game executable is unavailable.";
        return false;
    }
    if (header[4] == 2 &&
        (fileSize < 64 || !readAt(52, header.data() + 52, 12, error))) {
        detail::setError(error,
                         L"The game executable has a truncated ELF64 header.");
        return false;
    }
    if (!std::equal(
            header.begin(), header.begin() + 4,
            std::array<std::uint8_t, 4>{0x7f, 'E', 'L', 'F'}.begin()) ||
        (header[4] != 1 && header[4] != 2) || header[5] != 1) {
        detail::setError(error,
                         L"The game executable has an unsupported ELF format.");
        return false;
    }
    const unsigned elfClass = header[4];
    const std::uint16_t machine = detail::u16(header.data() + 18);
    const std::uint64_t programOffset = elfClass == 1
        ? detail::u32(header.data() + 28)
        : detail::u64(header.data() + 32);
    const std::uint16_t entrySize =
        detail::u16(header.data() + (elfClass == 1 ? 42 : 54));
    const std::uint16_t entryCount =
        detail::u16(header.data() + (elfClass == 1 ? 44 : 56));
    const unsigned minimum = elfClass == 1 ? 32 : 56;
    if (entryCount > 4096 ||
        (entryCount && (entrySize < minimum || entrySize > 4096)) ||
        programOffset > fileSize ||
        (entryCount && static_cast<std::uint64_t>(entryCount) * entrySize >
            fileSize - programOffset)) {
        detail::setError(error,
                         L"The game executable has invalid program headers.");
        return false;
    }
    for (unsigned index = 0; index < entryCount; ++index) {
        std::vector<std::uint8_t> entry(entrySize);
        if (!readAt(programOffset + static_cast<std::uint64_t>(index) * entrySize,
                    entry.data(), entry.size(), error))
            return false;
        if (detail::u32(entry.data()) != 3) continue;
        const std::uint64_t offset = elfClass == 1
            ? detail::u32(entry.data() + 4)
            : detail::u64(entry.data() + 8);
        const std::uint64_t size = elfClass == 1
            ? detail::u32(entry.data() + 16)
            : detail::u64(entry.data() + 32);
        if (!size || size > 4096 || offset > fileSize ||
            size > fileSize - offset) {
            detail::setError(
                error, L"The game executable has an invalid interpreter path.");
            return false;
        }
        std::vector<char> encoded(static_cast<size_t>(size));
        if (!readAt(offset, encoded.data(), encoded.size(), error))
            return false;
        const auto nul = std::find(encoded.begin(), encoded.end(), '\0');
        identity->interpreter.assign(encoded.begin(), nul);
        if (!detail::validUtf8(identity->interpreter)) {
            detail::setError(
                error, L"The game executable interpreter is not valid UTF-8.");
            return false;
        }
        break;
    }
    if (elfClass == 1 && machine == 40) {
        identity->platform = identity->interpreter.empty() ? "spike1" : "spike2";
        identity->guestAbi = "armhf";
    } else if ((source == ElfSource::Prepared || card::hasReader) &&
               card::extendedElf(elfClass, machine)) {
        identity->platform = card::additional.platform;
        identity->guestAbi = card::additional.abi;
    } else {
        detail::setError(
            error, L"The game executable uses a platform unsupported by this build.");
        return false;
    }
    return true;
}

}  // namespace

bool inspectElfHead(const std::vector<std::uint8_t> &head,
                    std::uint64_t fileSize, ElfIdentity *identity,
                    std::wstring *error, ElfSource source) {
    if (!identity) return false;
    *identity = {};
    return parseElfIdentity(
        [&](std::uint64_t offset, void *output, size_t bytes,
            std::wstring *readError) {
            if (offset > head.size() || bytes > head.size() - offset) {
                detail::setError(readError,
                                 L"The game executable's headers lie beyond the bytes read.");
                return false;
            }
            std::copy_n(head.data() + offset, bytes,
                        static_cast<std::uint8_t *>(output));
            return true;
        },
        fileSize, identity, error, source);
}

#ifdef _WIN32
bool inspectElfFile(const std::wstring &path, ElfIdentity *identity,
                    FileDigests *digests, std::wstring *error) {
    if (!identity) return false;
    *identity = {};
    if (digests) *digests = {};
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                              nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL,
                              nullptr);
    BY_HANDLE_FILE_INFORMATION before{}, after{};
    LARGE_INTEGER fileSize{};
    if (file == INVALID_HANDLE_VALUE ||
        !GetFileInformationByHandle(file, &before) ||
        !GetFileSizeEx(file, &fileSize)) {
        if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
        detail::setError(error, L"The game executable is unavailable.");
        return false;
    }
    if (!parseElfIdentity(
            [&](std::uint64_t offset, void *output, size_t bytes,
                std::wstring *readError) {
                return detail::readAt(file, offset, output, bytes, readError);
            },
            static_cast<std::uint64_t>(fileSize.QuadPart), identity, error)) {
        CloseHandle(file);
        return false;
    }
    const bool hashed = !digests || detail::hashOpenFile(file, digests, error);
    // Whatever was read must describe one unchanged file.
    const bool stable = GetFileInformationByHandle(file, &after) &&
                        detail::sameIdentity(before, after);
    CloseHandle(file);
    if (!hashed || !stable) {
        if (hashed)
            detail::setError(
                error, L"The game executable changed while inspected.");
        return false;
    }
    return true;
}

#else
bool inspectElfFile(const std::wstring &path, ElfIdentity *identity,
                    FileDigests *digests, std::wstring *error) {
    if (!identity) return false;
    *identity = {};
    io::File file;
    if (!file.open(path)) {
        detail::setError(error, L"The game executable is unavailable.");
        return false;
    }
    if (!parseElfIdentity([&](std::uint64_t offset, void *data, size_t bytes, std::wstring *why) {
            if (file.read(offset, data, bytes)) return true;
            detail::setError(why, L"The game executable could not be read.");
            return false;
        }, file.size(), identity, error)) return false;
    return !digests || hashFile(path, digests, error);
}
#endif

bool elfLoaderMatches(const std::wstring &path, std::string_view guestAbi) {
    std::array<std::uint8_t, 20> header{};
    io::File file;
    if (!file.open(path) || !file.read(0, header.data(), header.size()) ||
        header[0] != 0x7f || header[1] != 'E' ||
        header[2] != 'L' || header[3] != 'F' || header[5] != 1)
        return false;
    return guestAbi == "armhf"
        ? header[4] == 1 && detail::u16(header.data() + 18) == 40
        : card::extendedAbi(guestAbi) &&
              card::extendedElf(header[4], detail::u16(header.data() + 18));
}

}  // namespace kiki::native::package
