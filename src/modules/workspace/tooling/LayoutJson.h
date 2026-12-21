#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

// An order-preserving JSON model for the playfield firmware layout files.
//
// The shipped bundle's layout.json is byte-for-byte the Kiki profile's
// ui_profile_firmware.json (Python json.dumps(indent=2), no trailing
// newline, device ids in Kiki's own order). Editing must keep it that way so
// copying the file back into Kiki is a positions-only diff. The repository's
// core/Json sorts object keys and discards number tokens, so it cannot round
// trip these files; this small model keeps object key order and the exact
// number token text, and re-emits json.dumps(indent=2) formatting.
namespace kiki::native::layout_json {

class Value {
public:
    enum class Type { Null, Boolean, Number, String, Array, Object };
    using Member = std::pair<std::string, Value>;

    Type type = Type::Null;
    bool boolean = false;
    std::string number;          // verbatim token, e.g. "0.707", "0.0", "1.0"
    std::string text;            // decoded string contents
    std::vector<Value> items;    // array elements, in order
    std::vector<Member> members; // object members, in insertion order

    static Value makeArray() { Value v; v.type = Type::Array; return v; }
    static Value makeObject() { Value v; v.type = Type::Object; return v; }
    static Value makeString(std::string s) {
        Value v; v.type = Type::String; v.text = std::move(s); return v;
    }
    static Value makeNumberToken(std::string token) {
        Value v; v.type = Type::Number; v.number = std::move(token); return v;
    }

    bool isObject() const { return type == Type::Object; }
    bool isArray() const { return type == Type::Array; }

    // Object access preserving order. find returns nullptr when absent.
    const Value *find(std::string_view key) const;
    Value *find(std::string_view key);
    // Set an existing member in place, or append it keeping insertion order.
    void set(std::string_view key, Value value);
};

// Parse the subset the layout files use (objects, arrays, strings, numbers,
// true/false/null). Number tokens are preserved verbatim. Returns false and
// sets error on malformed input.
bool parse(std::string_view input, Value *out, std::string *error = nullptr);

// Serialize exactly like Python json.dumps(value, indent=2): two-space
// indent, ": " after keys, "," between items, ASCII-escaped strings, number
// tokens emitted verbatim, and no trailing newline.
std::string serialize(const Value &value);

// Format a clamped [0, 1] position component the way the layout files store
// it: rounded to four decimals, "0.0"/"1.0" for whole values, trailing
// zeros stripped otherwise. Matches json.dumps of Python's round(v, 4).
std::string positionToken(double value);

}  // namespace kiki::native::layout_json
