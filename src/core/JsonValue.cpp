#include "JsonParser.h"

#include <charconv>
#include <utility>

namespace kiki::native::json {
namespace {

const std::string kEmptyString;
const Value::Array kEmptyArray;
const Value::Object kEmptyObject;

}  // namespace

Value::Value(bool boolean) : type_(Type::Boolean), boolean_(boolean) {}
Value::Value(Number number) : type_(Type::Number), number_(std::move(number)) {}
Value::Value(std::string string)
    : type_(Type::String), string_(std::move(string)) {}
Value::Value(Array array) : type_(Type::Array), array_(std::move(array)) {}
Value::Value(Object object) : type_(Type::Object), object_(std::move(object)) {}

bool Value::boolean(bool fallback) const {
    return isBoolean() ? boolean_ : fallback;
}
const std::string &Value::numberToken() const {
    return isNumber() ? number_.token : kEmptyString;
}
const std::string &Value::string() const {
    return isString() ? string_ : kEmptyString;
}
const Value::Array &Value::array() const {
    return isArray() ? array_ : kEmptyArray;
}
const Value::Object &Value::object() const {
    return isObject() ? object_ : kEmptyObject;
}
const Value *Value::find(std::string_view key) const {
    if (!isObject()) return nullptr;
    const auto found = object_.find(key);
    return found == object_.end() ? nullptr : &found->second;
}
bool Value::integer(std::int64_t *value) const {
    if (!value || !isNumber() ||
        number_.token.find_first_of(".eE") != std::string::npos)
        return false;
    const char *begin = number_.token.data();
    const char *end = begin + number_.token.size();
    const auto parsed = std::from_chars(begin, end, *value);
    return parsed.ec == std::errc() && parsed.ptr == end;
}
bool Value::unsignedInteger(std::uint64_t *value) const {
    if (!value || !isNumber() || number_.token.empty() ||
        number_.token.front() == '-' ||
        number_.token.find_first_of(".eE") != std::string::npos)
        return false;
    const char *begin = number_.token.data();
    const char *end = begin + number_.token.size();
    const auto parsed = std::from_chars(begin, end, *value);
    return parsed.ec == std::errc() && parsed.ptr == end;
}

bool parse(std::string_view input, Value *value, std::string *error,
           size_t maximumBytes) {
    if (!value) {
        if (error) *error = "JSON output is missing";
        return false;
    }
    *value = Value();
    if (input.empty() || input.size() > maximumBytes) {
        if (error) *error = "JSON input is empty or exceeds its size limit";
        return false;
    }
    return detail::Parser(input).run(value, error);
}

}  // namespace kiki::native::json
