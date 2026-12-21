#include "JsonParser.h"

#include <cctype>
#include <utility>

namespace kiki::native::json::detail {

bool Parser::run(Value *value, std::string *error) {
    skipWhitespace();
    if (!readValue(value, 0)) return finishError(error);
    skipWhitespace();
    if (position_ != input_.size()) {
        fail("unexpected content after the JSON value");
        return finishError(error);
    }
    if (error) error->clear();
    return true;
}

bool Parser::finishError(std::string *error) const {
    if (error)
        *error = "JSON byte " + std::to_string(position_) + ": " + error_;
    return false;
}

void Parser::fail(const char *message) {
    if (error_.empty()) error_ = message;
}

void Parser::skipWhitespace() {
    while (position_ < input_.size()) {
        const char character = input_[position_];
        if (character != ' ' && character != '\t' && character != '\r' &&
            character != '\n')
            break;
        ++position_;
    }
}

bool Parser::consume(std::string_view token) {
    if (input_.substr(position_, token.size()) != token) return false;
    position_ += token.size();
    return true;
}

bool Parser::readValue(Value *value, size_t depth) {
    if (depth > 64) {
        fail("maximum nesting depth exceeded");
        return false;
    }
    skipWhitespace();
    if (position_ >= input_.size()) {
        fail("expected a value");
        return false;
    }
    switch (input_[position_]) {
        case 'n':
            if (consume("null")) {
                *value = Value();
                return true;
            }
            break;
        case 't':
            if (consume("true")) {
                *value = Value(true);
                return true;
            }
            break;
        case 'f':
            if (consume("false")) {
                *value = Value(false);
                return true;
            }
            break;
        case '"': {
            std::string string;
            if (!readString(&string)) return false;
            *value = Value(std::move(string));
            return true;
        }
        case '[': return readArray(value, depth + 1);
        case '{': return readObject(value, depth + 1);
        default:
            if (input_[position_] == '-' ||
                std::isdigit(static_cast<unsigned char>(input_[position_])))
                return readNumber(value);
            break;
    }
    fail("invalid value");
    return false;
}

bool Parser::readNumber(Value *value) {
    const size_t start = position_;
    if (input_[position_] == '-') ++position_;
    if (position_ >= input_.size()) {
        fail("truncated number");
        return false;
    }
    if (input_[position_] == '0') {
        ++position_;
        if (position_ < input_.size() &&
            std::isdigit(static_cast<unsigned char>(input_[position_]))) {
            fail("leading zero in number");
            return false;
        }
    } else if (input_[position_] >= '1' && input_[position_] <= '9') {
        while (position_ < input_.size() &&
               std::isdigit(static_cast<unsigned char>(input_[position_])))
            ++position_;
    } else {
        fail("invalid number integer part");
        return false;
    }
    if (position_ < input_.size() && input_[position_] == '.') {
        ++position_;
        const size_t digits = position_;
        while (position_ < input_.size() &&
               std::isdigit(static_cast<unsigned char>(input_[position_])))
            ++position_;
        if (position_ == digits) {
            fail("number fraction has no digits");
            return false;
        }
    }
    if (position_ < input_.size() &&
        (input_[position_] == 'e' || input_[position_] == 'E')) {
        ++position_;
        if (position_ < input_.size() &&
            (input_[position_] == '+' || input_[position_] == '-'))
            ++position_;
        const size_t digits = position_;
        while (position_ < input_.size() &&
               std::isdigit(static_cast<unsigned char>(input_[position_])))
            ++position_;
        if (position_ == digits) {
            fail("number exponent has no digits");
            return false;
        }
    }
    *value = Value(Number{std::string(input_.substr(start, position_ - start))});
    return true;
}

bool Parser::readArray(Value *value, size_t depth) {
    ++position_;
    Value::Array array;
    skipWhitespace();
    if (position_ < input_.size() && input_[position_] == ']') {
        ++position_;
        *value = Value(std::move(array));
        return true;
    }
    while (true) {
        Value item;
        if (!readValue(&item, depth)) return false;
        array.push_back(std::move(item));
        skipWhitespace();
        if (position_ >= input_.size()) break;
        if (input_[position_] == ']') {
            ++position_;
            *value = Value(std::move(array));
            return true;
        }
        if (input_[position_++] != ',') break;
    }
    fail("unterminated array");
    return false;
}

bool Parser::readObject(Value *value, size_t depth) {
    ++position_;
    Value::Object object;
    skipWhitespace();
    if (position_ < input_.size() && input_[position_] == '}') {
        ++position_;
        *value = Value(std::move(object));
        return true;
    }
    while (true) {
        skipWhitespace();
        if (position_ >= input_.size() || input_[position_] != '"') {
            fail("object key must be a string");
            return false;
        }
        std::string key;
        if (!readString(&key)) return false;
        skipWhitespace();
        if (position_ >= input_.size() || input_[position_++] != ':') {
            fail("object key is missing a colon");
            return false;
        }
        Value item;
        if (!readValue(&item, depth)) return false;
        if (!object.emplace(std::move(key), std::move(item)).second) {
            fail("duplicate object key");
            return false;
        }
        skipWhitespace();
        if (position_ >= input_.size()) break;
        if (input_[position_] == '}') {
            ++position_;
            *value = Value(std::move(object));
            return true;
        }
        if (input_[position_++] != ',') break;
    }
    fail("unterminated object");
    return false;
}

}  // namespace kiki::native::json::detail
