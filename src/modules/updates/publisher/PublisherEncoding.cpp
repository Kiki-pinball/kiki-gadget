#define WIN32_LEAN_AND_MEAN
#include "Publisher.h"

#include <windows.h>

#include <algorithm>
#include <cctype>

namespace kiki::publisher {

std::string utf8(std::wstring_view text) {
    if (text.empty()) return {};
    const int length = WideCharToMultiByte(
        CP_UTF8, WC_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()),
        nullptr, 0, nullptr, nullptr);
    if (length <= 0) return {};
    std::string output(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, text.data(),
                        static_cast<int>(text.size()), output.data(), length,
                        nullptr, nullptr);
    return output;
}

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char character) {
                       return static_cast<char>(std::tolower(character));
                   });
    return value;
}

bool hex(std::string_view value, size_t length) {
    return value.size() == length &&
        std::all_of(value.begin(), value.end(), [](unsigned char character) {
            return std::isxdigit(character) != 0;
        });
}

std::string json(std::string_view value) {
    std::string output;
    output.reserve(value.size() + 16);
    for (unsigned char character : value) {
        switch (character) {
            case '"': output += "\\\""; break;
            case '\\': output += "\\\\"; break;
            case '\b': output += "\\b"; break;
            case '\f': output += "\\f"; break;
            case '\n': output += "\\n"; break;
            case '\r': output += "\\r"; break;
            case '\t': output += "\\t"; break;
            default:
                if (character < 0x20) {
                    static constexpr char digits[] = "0123456789abcdef";
                    output += "\\u00";
                    output.push_back(digits[character >> 4]);
                    output.push_back(digits[character & 15]);
                } else {
                    output.push_back(static_cast<char>(character));
                }
        }
    }
    return output;
}

std::string base64(const Bytes &bytes) {
    static constexpr char digits[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string output;
    output.reserve((bytes.size() + 2) / 3 * 4);
    for (size_t offset = 0; offset < bytes.size(); offset += 3) {
        const size_t remaining = bytes.size() - offset;
        const std::uint32_t value =
            static_cast<std::uint32_t>(bytes[offset]) << 16 |
            (remaining > 1
                 ? static_cast<std::uint32_t>(bytes[offset + 1]) << 8 : 0) |
            (remaining > 2 ? bytes[offset + 2] : 0);
        output.push_back(digits[(value >> 18) & 63]);
        output.push_back(digits[(value >> 12) & 63]);
        output.push_back(remaining > 1 ? digits[(value >> 6) & 63] : '=');
        output.push_back(remaining > 2 ? digits[value & 63] : '=');
    }
    return output;
}

}  // namespace kiki::publisher
