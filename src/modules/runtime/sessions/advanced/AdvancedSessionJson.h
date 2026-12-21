#pragma once

#include "../../../../core/Json.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::advanced_session::detail {

std::string encodeHex(const std::vector<std::uint8_t> &bytes);
bool decodeHex(std::string_view text, std::vector<std::uint8_t> *bytes);
bool parseResult(const std::string &bytes, json::Value *value,
                 std::wstring *error);
std::uint64_t unsignedField(const json::Value &object,
                            std::string_view key);
std::wstring stringField(const json::Value &object, std::string_view key);

}  // namespace kiki::native::advanced_session::detail
