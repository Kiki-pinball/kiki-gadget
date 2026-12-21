#include "RemoteSession.h"

namespace kiki::native::remote {
namespace {

std::string escape(std::wstring_view value) {
    const std::string encoded = utf8(std::wstring(value));
    std::string result;
    for (char character : encoded) {
        if (character == '\\' || character == '"') result.push_back('\\');
        if (static_cast<unsigned char>(character) >= 0x20)
            result.push_back(character);
    }
    return result;
}

}  // namespace

std::string ownershipCommand(bool acquire) {
    return std::string("{\"cmd\":\"input_ownership\",\"action\":\"") +
           (acquire ? "acquire" : "release") + "\"}\n";
}

std::string switchCommand(std::wstring_view manualId, std::string_view action,
                          int holdMilliseconds) {
    return "{\"cmd\":\"switch\",\"action\":\"" + std::string(action) +
           "\",\"manual_id\":\"" + escape(manualId) + "\",\"hold_ms\":" +
           std::to_string(holdMilliseconds) + "}\n";
}

std::string runtimeRequestCommand(std::uint64_t requestId,
                                  std::string_view operation,
                                  std::string_view parametersJson) {
    return "{\"cmd\":\"runtime_request\",\"request_id\":" +
           std::to_string(requestId) + ",\"operation\":\"" +
           std::string(operation) + "\",\"parameters\":" +
           std::string(parametersJson.empty() ? "{}" : parametersJson) +
           "}\n";
}

}  // namespace kiki::native::remote
