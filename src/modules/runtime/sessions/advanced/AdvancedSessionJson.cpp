#include "AdvancedSessionJson.h"

#include "AdvancedSession.h"

namespace kiki::native::advanced_session::detail {

std::string encodeHex(const std::vector<std::uint8_t> &bytes) {
    static constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(bytes.size() * 2u);
    for (std::uint8_t byte : bytes) {
        result.push_back(digits[byte >> 4u]);
        result.push_back(digits[byte & 0x0fu]);
    }
    return result;
}

bool decodeHex(std::string_view text, std::vector<std::uint8_t> *bytes) {
    if (!bytes || (text.size() & 1u)) return false;
    bytes->clear();
    auto nibble = [](char value) -> int {
        if (value >= '0' && value <= '9') return value - '0';
        if (value >= 'a' && value <= 'f') return value - 'a' + 10;
        return -1;
    };
    for (std::size_t index = 0; index < text.size(); index += 2u) {
        const int high = nibble(text[index]);
        const int low = nibble(text[index + 1]);
        if (high < 0 || low < 0) return false;
        bytes->push_back(static_cast<std::uint8_t>((high << 4) | low));
    }
    return true;
}

bool parseResult(const std::string &bytes, json::Value *value,
                 std::wstring *error) {
    std::string parseError;
    if (json::parse(bytes, value, &parseError, 4 * 1024 * 1024)) return true;
    if (error) *error = L"Invalid advanced response: " + wide(parseError);
    return false;
}

std::uint64_t unsignedField(const json::Value &object,
                            std::string_view key) {
    std::uint64_t value = 0;
    const auto *field = object.find(key);
    if (field) field->unsignedInteger(&value);
    return value;
}

std::wstring stringField(const json::Value &object, std::string_view key) {
    const auto *field = object.find(key);
    return field && field->isString() ? wide(field->string()) : std::wstring();
}

}  // namespace kiki::native::advanced_session::detail
