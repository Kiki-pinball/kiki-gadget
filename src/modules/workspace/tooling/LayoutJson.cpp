#include "LayoutJson.h"

#include <array>
#include <cmath>
#include <cstdio>

namespace kiki::native::layout_json {
namespace {

class Parser {
public:
    Parser(std::string_view input, std::string *error)
        : input_(input), error_(error) {}

    bool run(Value *out) {
        skipWhitespace();
        if (!parseValue(out)) return false;
        skipWhitespace();
        if (position_ != input_.size()) return fail("trailing content");
        return true;
    }

private:
    bool fail(const char *message) {
        if (error_) *error_ = message;
        return false;
    }

    void skipWhitespace() {
        while (position_ < input_.size()) {
            const char c = input_[position_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') ++position_;
            else break;
        }
    }

    bool parseValue(Value *out) {
        skipWhitespace();
        if (position_ >= input_.size()) return fail("unexpected end");
        const char c = input_[position_];
        switch (c) {
            case '{': return parseObject(out);
            case '[': return parseArray(out);
            case '"': {
                std::string text;
                if (!parseString(&text)) return false;
                *out = Value::makeString(std::move(text));
                return true;
            }
            case 't': case 'f': return parseBoolean(out);
            case 'n': return parseNull(out);
            default: return parseNumber(out);
        }
    }

    bool parseObject(Value *out) {
        *out = Value::makeObject();
        ++position_;  // consume '{'
        skipWhitespace();
        if (position_ < input_.size() && input_[position_] == '}') {
            ++position_;
            return true;
        }
        while (true) {
            skipWhitespace();
            if (position_ >= input_.size() || input_[position_] != '"')
                return fail("expected object key");
            std::string key;
            if (!parseString(&key)) return false;
            skipWhitespace();
            if (position_ >= input_.size() || input_[position_] != ':')
                return fail("expected ':'");
            ++position_;
            Value member;
            if (!parseValue(&member)) return false;
            out->members.emplace_back(std::move(key), std::move(member));
            skipWhitespace();
            if (position_ >= input_.size()) return fail("unterminated object");
            const char c = input_[position_++];
            if (c == ',') continue;
            if (c == '}') return true;
            return fail("expected ',' or '}'");
        }
    }

    bool parseArray(Value *out) {
        *out = Value::makeArray();
        ++position_;  // consume '['
        skipWhitespace();
        if (position_ < input_.size() && input_[position_] == ']') {
            ++position_;
            return true;
        }
        while (true) {
            Value item;
            if (!parseValue(&item)) return false;
            out->items.push_back(std::move(item));
            skipWhitespace();
            if (position_ >= input_.size()) return fail("unterminated array");
            const char c = input_[position_++];
            if (c == ',') continue;
            if (c == ']') return true;
            return fail("expected ',' or ']'");
        }
    }

    bool parseString(std::string *out) {
        ++position_;  // consume opening quote
        while (position_ < input_.size()) {
            const char c = input_[position_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (position_ >= input_.size()) break;
                const char escape = input_[position_++];
                switch (escape) {
                    case '"': out->push_back('"'); break;
                    case '\\': out->push_back('\\'); break;
                    case '/': out->push_back('/'); break;
                    case 'b': out->push_back('\b'); break;
                    case 'f': out->push_back('\f'); break;
                    case 'n': out->push_back('\n'); break;
                    case 'r': out->push_back('\r'); break;
                    case 't': out->push_back('\t'); break;
                    case 'u': {
                        if (position_ + 4 > input_.size())
                            return fail("truncated \\u escape");
                        unsigned code = 0;
                        for (int i = 0; i < 4; ++i) {
                            code <<= 4;
                            const char h = input_[position_++];
                            if (h >= '0' && h <= '9') code |= unsigned(h - '0');
                            else if (h >= 'a' && h <= 'f') code |= unsigned(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') code |= unsigned(h - 'A' + 10);
                            else return fail("bad \\u escape");
                        }
                        appendUtf8(out, code);
                        break;
                    }
                    default: return fail("bad string escape");
                }
            } else {
                out->push_back(c);
            }
        }
        return fail("unterminated string");
    }

    static void appendUtf8(std::string *out, unsigned code) {
        if (code < 0x80) {
            out->push_back(char(code));
        } else if (code < 0x800) {
            out->push_back(char(0xC0 | (code >> 6)));
            out->push_back(char(0x80 | (code & 0x3F)));
        } else {
            out->push_back(char(0xE0 | (code >> 12)));
            out->push_back(char(0x80 | ((code >> 6) & 0x3F)));
            out->push_back(char(0x80 | (code & 0x3F)));
        }
    }

    bool parseNumber(Value *out) {
        const size_t start = position_;
        if (position_ < input_.size() &&
            (input_[position_] == '-' || input_[position_] == '+'))
            ++position_;
        bool any = false;
        while (position_ < input_.size()) {
            const char c = input_[position_];
            if ((c >= '0' && c <= '9') || c == '.' || c == 'e' || c == 'E' ||
                c == '+' || c == '-') {
                any = true;
                ++position_;
            } else {
                break;
            }
        }
        if (!any) return fail("expected number");
        *out = Value::makeNumberToken(
            std::string(input_.substr(start, position_ - start)));
        return true;
    }

    bool parseBoolean(Value *out) {
        if (input_.compare(position_, 4, "true") == 0) {
            position_ += 4;
            out->type = Value::Type::Boolean;
            out->boolean = true;
            return true;
        }
        if (input_.compare(position_, 5, "false") == 0) {
            position_ += 5;
            out->type = Value::Type::Boolean;
            out->boolean = false;
            return true;
        }
        return fail("expected boolean");
    }

    bool parseNull(Value *out) {
        if (input_.compare(position_, 4, "null") == 0) {
            position_ += 4;
            out->type = Value::Type::Null;
            return true;
        }
        return fail("expected null");
    }

    std::string_view input_;
    std::string *error_ = nullptr;
    size_t position_ = 0;
};

void encodeString(const std::string &text, std::string *out) {
    out->push_back('"');
    for (const unsigned char c : text) {
        switch (c) {
            case '"': out->append("\\\""); break;
            case '\\': out->append("\\\\"); break;
            case '\b': out->append("\\b"); break;
            case '\f': out->append("\\f"); break;
            case '\n': out->append("\\n"); break;
            case '\r': out->append("\\r"); break;
            case '\t': out->append("\\t"); break;
            default:
                if (c < 0x20 || c >= 0x7F) {
                    // json.dumps defaults to ensure_ascii: escape as \uXXXX.
                    // Layout paths are ASCII, so this is a rarely used guard.
                    std::array<char, 8> buffer{};
                    std::snprintf(buffer.data(), buffer.size(), "\\u%04x", c);
                    out->append(buffer.data());
                } else {
                    out->push_back(char(c));
                }
        }
    }
    out->push_back('"');
}

void encode(const Value &value, unsigned depth, std::string *out) {
    const std::string indent((depth + 1) * 2, ' ');
    const std::string closingIndent(depth * 2, ' ');
    switch (value.type) {
        case Value::Type::Null: out->append("null"); return;
        case Value::Type::Boolean: out->append(value.boolean ? "true" : "false"); return;
        case Value::Type::Number: out->append(value.number); return;
        case Value::Type::String: encodeString(value.text, out); return;
        case Value::Type::Array:
            if (value.items.empty()) { out->append("[]"); return; }
            out->append("[\n");
            for (size_t i = 0; i < value.items.size(); ++i) {
                out->append(indent);
                encode(value.items[i], depth + 1, out);
                out->append(i + 1 < value.items.size() ? ",\n" : "\n");
            }
            out->append(closingIndent);
            out->push_back(']');
            return;
        case Value::Type::Object:
            if (value.members.empty()) { out->append("{}"); return; }
            out->append("{\n");
            for (size_t i = 0; i < value.members.size(); ++i) {
                out->append(indent);
                encodeString(value.members[i].first, out);
                out->append(": ");
                encode(value.members[i].second, depth + 1, out);
                out->append(i + 1 < value.members.size() ? ",\n" : "\n");
            }
            out->append(closingIndent);
            out->push_back('}');
            return;
    }
}

}  // namespace

const Value *Value::find(std::string_view key) const {
    for (const Member &member : members)
        if (member.first == key) return &member.second;
    return nullptr;
}

Value *Value::find(std::string_view key) {
    for (Member &member : members)
        if (member.first == key) return &member.second;
    return nullptr;
}

void Value::set(std::string_view key, Value value) {
    for (Member &member : members) {
        if (member.first == key) {
            member.second = std::move(value);
            return;
        }
    }
    members.emplace_back(std::string(key), std::move(value));
}

bool parse(std::string_view input, Value *out, std::string *error) {
    return Parser(input, error).run(out);
}

std::string serialize(const Value &value) {
    std::string out;
    encode(value, 0, &out);
    return out;
}

std::string positionToken(double value) {
    if (!(value > 0.0)) value = 0.0;   // also normalizes NaN and -0.0
    if (value > 1.0) value = 1.0;
    const double rounded = std::round(value * 10000.0) / 10000.0;
    const double whole = std::round(rounded);
    if (std::fabs(rounded - whole) < 1e-9) {
        // json.dumps writes whole floats as "0.0" / "1.0".
        return whole >= 0.5 ? "1.0" : "0.0";
    }
    std::array<char, 32> buffer{};
    std::snprintf(buffer.data(), buffer.size(), "%.4f", rounded);
    std::string token(buffer.data());
    // Strip trailing zeros, keeping at least one digit after the point.
    size_t end = token.size();
    while (end > 0 && token[end - 1] == '0') --end;
    if (end > 0 && token[end - 1] == '.') ++end;
    token.resize(end);
    return token;
}

}  // namespace kiki::native::layout_json
