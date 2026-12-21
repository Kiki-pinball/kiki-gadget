#include "JsonParser.h"

namespace kiki::native::json::detail {

bool Parser::hexDigit(char character, uint32_t *value) {
    if (character >= '0' && character <= '9')
        *value = static_cast<uint32_t>(character - '0');
    else if (character >= 'a' && character <= 'f')
        *value = static_cast<uint32_t>(character - 'a' + 10);
    else if (character >= 'A' && character <= 'F')
        *value = static_cast<uint32_t>(character - 'A' + 10);
    else
        return false;
    return true;
}

bool Parser::readHexQuad(uint32_t *value) {
    if (position_ + 4 > input_.size()) return false;
    uint32_t result = 0;
    for (int index = 0; index < 4; ++index) {
        uint32_t digit = 0;
        if (!hexDigit(input_[position_++], &digit)) return false;
        result = (result << 4) | digit;
    }
    *value = result;
    return true;
}

void Parser::appendUtf8(std::string *output, uint32_t codePoint) {
    if (codePoint <= 0x7f) {
        output->push_back(static_cast<char>(codePoint));
    } else if (codePoint <= 0x7ff) {
        output->push_back(static_cast<char>(0xc0 | (codePoint >> 6)));
        output->push_back(static_cast<char>(0x80 | (codePoint & 0x3f)));
    } else if (codePoint <= 0xffff) {
        output->push_back(static_cast<char>(0xe0 | (codePoint >> 12)));
        output->push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3f)));
        output->push_back(static_cast<char>(0x80 | (codePoint & 0x3f)));
    } else {
        output->push_back(static_cast<char>(0xf0 | (codePoint >> 18)));
        output->push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3f)));
        output->push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3f)));
        output->push_back(static_cast<char>(0x80 | (codePoint & 0x3f)));
    }
}

bool Parser::readUtf8(std::string *output, size_t start, unsigned char first) {
    size_t length = 0;
    uint32_t codePoint = 0;
    if ((first & 0xe0) == 0xc0) {
        length = 2;
        codePoint = first & 0x1f;
    } else if ((first & 0xf0) == 0xe0) {
        length = 3;
        codePoint = first & 0x0f;
    } else if ((first & 0xf8) == 0xf0) {
        length = 4;
        codePoint = first & 0x07;
    } else {
        fail("invalid UTF-8 in string");
        return false;
    }
    if (start + length > input_.size()) {
        fail("truncated UTF-8 in string");
        return false;
    }
    for (size_t index = 1; index < length; ++index) {
        const unsigned char tail = static_cast<unsigned char>(input_[start + index]);
        if ((tail & 0xc0) != 0x80) {
            fail("invalid UTF-8 continuation byte");
            return false;
        }
        codePoint = (codePoint << 6) | (tail & 0x3f);
    }
    const uint32_t minimum = length == 2 ? 0x80
        : length == 3 ? 0x800 : 0x10000;
    if (codePoint < minimum || codePoint > 0x10ffff ||
        (codePoint >= 0xd800 && codePoint <= 0xdfff)) {
        fail("non-canonical UTF-8 in string");
        return false;
    }
    output->append(input_.substr(start, length));
    position_ = start + length;
    return true;
}

bool Parser::readString(std::string *output) {
    if (input_[position_++] != '"') return false;
    output->clear();
    while (position_ < input_.size()) {
        const unsigned char character =
            static_cast<unsigned char>(input_[position_++]);
        if (character == '"') return true;
        if (character < 0x20) {
            fail("unescaped control character in string");
            return false;
        }
        if (character != '\\') {
            if (character < 0x80)
                output->push_back(static_cast<char>(character));
            else if (!readUtf8(output, position_ - 1, character))
                return false;
            continue;
        }
        if (position_ >= input_.size()) {
            fail("truncated string escape");
            return false;
        }
        const char escape = input_[position_++];
        switch (escape) {
            case '"': output->push_back('"'); break;
            case '\\': output->push_back('\\'); break;
            case '/': output->push_back('/'); break;
            case 'b': output->push_back('\b'); break;
            case 'f': output->push_back('\f'); break;
            case 'n': output->push_back('\n'); break;
            case 'r': output->push_back('\r'); break;
            case 't': output->push_back('\t'); break;
            case 'u': {
                uint32_t first = 0;
                if (!readHexQuad(&first)) {
                    fail("invalid Unicode escape");
                    return false;
                }
                uint32_t codePoint = first;
                if (first >= 0xd800 && first <= 0xdbff) {
                    if (!consume("\\u")) {
                        fail("high surrogate without a low surrogate");
                        return false;
                    }
                    uint32_t second = 0;
                    if (!readHexQuad(&second) || second < 0xdc00 ||
                        second > 0xdfff) {
                        fail("invalid low surrogate");
                        return false;
                    }
                    codePoint = 0x10000 + ((first - 0xd800) << 10) +
                                (second - 0xdc00);
                } else if (first >= 0xdc00 && first <= 0xdfff) {
                    fail("unexpected low surrogate");
                    return false;
                }
                appendUtf8(output, codePoint);
                break;
            }
            default:
                fail("unknown string escape");
                return false;
        }
    }
    fail("unterminated string");
    return false;
}

}  // namespace kiki::native::json::detail
