#include "Json.h"

namespace kiki::native::json {
namespace {

void appendEncodedString(std::string_view value, std::string *output) {
    static constexpr char hex[] = "0123456789abcdef";
    output->push_back('"');
    for (unsigned char character : value) {
        switch (character) {
            case '"': output->append("\\\""); break;
            case '\\': output->append("\\\\"); break;
            case '\b': output->append("\\b"); break;
            case '\f': output->append("\\f"); break;
            case '\n': output->append("\\n"); break;
            case '\r': output->append("\\r"); break;
            case '\t': output->append("\\t"); break;
            default:
                if (character < 0x20) {
                    output->append("\\u00");
                    output->push_back(hex[character >> 4u]);
                    output->push_back(hex[character & 0x0fu]);
                } else {
                    output->push_back(static_cast<char>(character));
                }
        }
    }
    output->push_back('"');
}

void appendIndent(std::string *output, unsigned depth, unsigned indent) {
    output->append(static_cast<size_t>(depth) * indent, ' ');
}

void appendEncoded(const Value &value, std::string *output,
                   unsigned depth, unsigned indent) {
    switch (value.type()) {
        case Value::Type::Null: output->append("null"); return;
        case Value::Type::Boolean:
            output->append(value.boolean() ? "true" : "false");
            return;
        case Value::Type::Number: output->append(value.numberToken()); return;
        case Value::Type::String:
            appendEncodedString(value.string(), output);
            return;
        case Value::Type::Array: {
            output->push_back('[');
            const auto &array = value.array();
            for (size_t index = 0; index < array.size(); ++index) {
                if (index) output->push_back(',');
                if (indent) {
                    output->push_back('\n');
                    appendIndent(output, depth + 1, indent);
                }
                appendEncoded(array[index], output, depth + 1, indent);
            }
            if (indent && !array.empty()) {
                output->push_back('\n');
                appendIndent(output, depth, indent);
            }
            output->push_back(']');
            return;
        }
        case Value::Type::Object: {
            output->push_back('{');
            size_t index = 0;
            for (const auto &[key, item] : value.object()) {
                if (index++) output->push_back(',');
                if (indent) {
                    output->push_back('\n');
                    appendIndent(output, depth + 1, indent);
                }
                appendEncodedString(key, output);
                output->append(indent ? ": " : ":");
                appendEncoded(item, output, depth + 1, indent);
            }
            if (indent && !value.object().empty()) {
                output->push_back('\n');
                appendIndent(output, depth, indent);
            }
            output->push_back('}');
            return;
        }
    }
}

}  // namespace

std::string encode(const Value &value, unsigned indent) {
    std::string output;
    appendEncoded(value, &output, 0, indent);
    return output;
}

}  // namespace kiki::native::json
