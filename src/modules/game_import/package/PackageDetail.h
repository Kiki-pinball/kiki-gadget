#pragma once

#include "../../../platform/ImportFile.h"

#include "Package.h"

namespace kiki::native::package::detail {

void setError(std::wstring *out, const std::wstring &message);
std::uint16_t u16(const std::uint8_t *bytes);
std::uint32_t u32(const std::uint8_t *bytes);
std::uint64_t u64(const std::uint8_t *bytes);
std::string hex(const std::uint8_t *bytes, size_t count);
bool validUtf8(std::string_view text);
#ifdef _WIN32
bool sameIdentity(const BY_HANDLE_FILE_INFORMATION &left,
                  const BY_HANDLE_FILE_INFORMATION &right);
bool readAt(HANDLE file, std::uint64_t offset, void *output, size_t bytes,
            std::wstring *error);
bool hashOpenFile(HANDLE file, FileDigests *digests, std::wstring *error);
bool hashFileRangeOnHandle(HANDLE file, std::uint64_t offset,
                           std::uint64_t size, FileDigests *digests,
                           std::wstring *error);
#endif

}  // namespace kiki::native::package::detail
