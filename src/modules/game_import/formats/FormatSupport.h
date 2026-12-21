#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace kiki::native::formats::detail {

void setError(std::wstring *out, const std::wstring &message);
std::uint32_t u32(const std::uint8_t *bytes);
std::uint64_t u64(const std::uint8_t *bytes);
bool readPrefix(const std::wstring &path, size_t maximum,
                std::vector<std::uint8_t> *bytes, std::wstring *error);
}  // namespace kiki::native::formats::detail
