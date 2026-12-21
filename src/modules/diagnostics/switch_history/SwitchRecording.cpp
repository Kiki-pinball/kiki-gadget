#include "SwitchRecording.h"
#include "core/Json.h"
#include "platform/windows/PortableEnvironment.h"

namespace kiki::native::switch_history {

std::string playtestJson(const Recording &recording, const std::wstring &name) {
    if (!recording.canSave()) return {};
    const auto quote = [](const std::wstring &value) { return json::encode(json::Value(utf8(value))); };
    std::string result = "{\n  \"schema\": \"kiki-playtest/v1\",\n  \"name\": " + quote(name) +
        ",\n  \"profiles\": [" + quote(recording.profile) +
        "],\n  \"description\": \"Recorded switch inputs. Restore the starting ROM state first. "
        "Replay uses absolute offsets with Windows timer precision; it does not replay ball physics.\",\n"
        "  \"actions\": [{\"name\": \"Replay recording\", \"steps\": [{\"end_us\": " +
        std::to_string(recording.endUs) + ", \"switch_timeline\": [\n";
    bool first = true;
    for (const auto &edge : recording.edges) {
        if (!first) result += ",\n";
        first = false;
        result += "    {\"id\": " + quote(edge.manualId) + ", \"name\": " + quote(edge.name) +
            ", \"at_us\": " + std::to_string((edge.timestampNs - recording.edges.front().timestampNs) / 1000) +
            ", \"closed\": " + (edge.closed ? "true" : "false") +
            ", \"source_sequence\": " + std::to_string(edge.sequence) +
            ", \"timestamp_ns\": " + std::to_string(edge.timestampNs) + "}";
    }
    return result + "\n  ]}]}]\n}\n";
}

} // namespace kiki::native::switch_history
