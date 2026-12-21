#include "InsiderConnectedCapture.h"

#include "../../../core/Json.h"
#include "../../../platform/windows/PortableEnvironment.h"

#include <utility>

namespace kiki::native::insider_connected {
namespace {

json::Value number(std::uint64_t value) {
    return json::Value(json::Number{std::to_string(value)});
}

}  // namespace

std::string encodeCaptureJsonl(const std::vector<RuntimeIcEvent> &events) {
    json::Value::Object header;
    header.emplace("record", json::Value(std::string("capture")));
    header.emplace("schema", number(1));
    std::string encoded =
        json::encode(json::Value(std::move(header)), 0) + "\n";
    for (const RuntimeIcEvent &event : events) {
        json::Value::Object item;
        item.emplace("record", json::Value(std::string("ic_event")));
        item.emplace("sequence", number(event.sequence));
        item.emplace("uptime_us", number(event.uptimeMicroseconds));
        item.emplace(
            "direction",
            json::Value(std::string(event.outgoing ? "out" : "in")));
        item.emplace("truncated", json::Value(event.truncated));
        item.emplace("http_status", number(
            event.httpStatus > 0 ? static_cast<std::uint64_t>(event.httpStatus)
                                 : 0));
        item.emplace("body_bytes", number(event.bodyBytes));
        item.emplace("method", json::Value(utf8(event.method)));
        item.emplace("url", json::Value(utf8(event.url)));
        item.emplace("content_type", json::Value(utf8(event.contentType)));
        item.emplace("body", json::Value(utf8(event.body)));
        encoded += json::encode(json::Value(std::move(item)), 0) + "\n";
    }
    return encoded;
}

}  // namespace kiki::native::insider_connected
