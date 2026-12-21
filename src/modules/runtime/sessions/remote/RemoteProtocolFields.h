#pragma once

#include "../../../../core/Json.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace kiki::native::remote { struct Snapshot; }

namespace kiki::native::remote::detail {

bool applyServerMessage(const json::Value &message, Snapshot *snapshot,
                        std::wstring *error);

inline constexpr int kProtocolVersion = 3;
inline constexpr std::size_t kMaximumLineBytes = 1024 * 1024;
inline constexpr std::size_t kMaximumOutputHistory = 4096;
inline constexpr std::size_t kMaximumDisplayTextHistory = 512;

std::wstring fieldString(const json::Value &value, std::string_view key);
double fieldNumber(const json::Value &value, std::string_view key);
bool fieldBoolean(const json::Value &value, std::string_view key);
std::uint64_t fieldUnsigned(const json::Value &value, std::string_view key);

}  // namespace kiki::native::remote::detail
