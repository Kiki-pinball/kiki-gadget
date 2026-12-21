#include "RemoteProtocolFields.h"

#include "RemoteSession.h"

#include <cstdlib>

namespace kiki::native::remote::detail {

std::wstring fieldString(const json::Value &value, std::string_view key) {
    const json::Value *field = value.find(key);
    return field && field->isString() ? wide(field->string()) : std::wstring();
}

double fieldNumber(const json::Value &value, std::string_view key) {
    const json::Value *field = value.find(key);
    if (!field || !field->isNumber()) return 0.0;
    return std::strtod(field->numberToken().c_str(), nullptr);
}

bool fieldBoolean(const json::Value &value, std::string_view key) {
    const json::Value *field = value.find(key);
    return field && field->isBoolean() && field->boolean();
}

std::uint64_t fieldUnsigned(const json::Value &value, std::string_view key) {
    std::uint64_t result = 0;
    const json::Value *field = value.find(key);
    if (field) field->unsignedInteger(&result);
    return result;
}

}  // namespace kiki::native::remote::detail
