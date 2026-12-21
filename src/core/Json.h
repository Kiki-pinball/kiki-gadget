#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace kiki::native::json {

struct Number {
    std::string token;
};

class Value {
public:
    enum class Type { Null, Boolean, Number, String, Array, Object };
    using Array = std::vector<Value>;
    using Object = std::map<std::string, Value, std::less<>>;

    Value() = default;
    explicit Value(bool boolean);
    explicit Value(Number number);
    explicit Value(std::string string);
    explicit Value(Array array);
    explicit Value(Object object);

    Type type() const { return type_; }
    bool isNull() const { return type_ == Type::Null; }
    bool isBoolean() const { return type_ == Type::Boolean; }
    bool isNumber() const { return type_ == Type::Number; }
    bool isString() const { return type_ == Type::String; }
    bool isArray() const { return type_ == Type::Array; }
    bool isObject() const { return type_ == Type::Object; }

    bool boolean(bool fallback = false) const;
    const std::string &numberToken() const;
    const std::string &string() const;
    const Array &array() const;
    const Object &object() const;
    const Value *find(std::string_view key) const;
    bool integer(std::int64_t *value) const;
    bool unsignedInteger(std::uint64_t *value) const;

private:
    Type type_ = Type::Null;
    bool boolean_ = false;
    Number number_;
    std::string string_;
    Array array_;
    Object object_;
};

bool parse(std::string_view input, Value *value, std::string *error = nullptr,
           size_t maximumBytes = 128 * 1024);
std::string encode(const Value &value, unsigned indent = 2);

}  // namespace kiki::native::json
