#pragma once

#include "Json.h"

namespace kiki::native::json::detail {

class Parser {
public:
    explicit Parser(std::string_view input) : input_(input) {}
    bool run(Value *value, std::string *error);

private:
    bool finishError(std::string *error) const;
    void fail(const char *message);
    void skipWhitespace();
    bool consume(std::string_view token);
    bool readValue(Value *value, size_t depth);
    static bool hexDigit(char character, uint32_t *value);
    bool readHexQuad(uint32_t *value);
    static void appendUtf8(std::string *output, uint32_t codePoint);
    bool readUtf8(std::string *output, size_t start, unsigned char first);
    bool readString(std::string *output);
    bool readNumber(Value *value);
    bool readArray(Value *value, size_t depth);
    bool readObject(Value *value, size_t depth);

    std::string_view input_;
    size_t position_ = 0;
    std::string error_;
};

}  // namespace kiki::native::json::detail
