#include "lsp/protocol/json.hpp"

#include <cmath>
#include <cstdlib>
#include <format>
#include <limits>
#include <utility>

namespace mosaic::lsp {

namespace {

void append_utf8(std::string& out, std::uint32_t codepoint) {
    if (codepoint <= 0x7FU) {
        out.push_back(static_cast<char>(codepoint));
        return;
    }
    if (codepoint <= 0x7FFU) {
        out.push_back(static_cast<char>(0xC0U | (codepoint >> 6U)));
        out.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
        return;
    }
    if (codepoint <= 0xFFFFU) {
        out.push_back(static_cast<char>(0xE0U | (codepoint >> 12U)));
        out.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU)));
        out.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
        return;
    }
    out.push_back(static_cast<char>(0xF0U | (codepoint >> 18U)));
    out.push_back(static_cast<char>(0x80U | ((codepoint >> 12U) & 0x3FU)));
    out.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3FU)));
    out.push_back(static_cast<char>(0x80U | (codepoint & 0x3FU)));
}

bool is_hex_digit(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

std::uint32_t hex_value(char c) {
    if (c >= '0' && c <= '9') {
        return static_cast<std::uint32_t>(c - '0');
    }
    if (c >= 'a' && c <= 'f') {
        return static_cast<std::uint32_t>(c - 'a') + 10U;
    }
    return static_cast<std::uint32_t>(c - 'A') + 10U;
}

class Parser {
  public:
    explicit Parser(std::string_view text) : text_(text) {
    }

    std::expected<Json, std::string> run() {
        skip_whitespace();
        Json value;
        if (!parse_value(value, 0)) {
            return std::unexpected(std::move(error_));
        }
        skip_whitespace();
        if (position_ != text_.size()) {
            return fail("trailing characters after the JSON value");
        }
        return value;
    }

  private:
    static constexpr int max_depth = 256;

    std::expected<Json, std::string> fail(std::string message) {
        if (error_.empty()) {
            error_ = std::format("{} at offset {}", std::move(message), position_);
        }
        return std::unexpected(error_);
    }

    bool fail_bool(std::string message) {
        if (error_.empty()) {
            error_ = std::format("{} at offset {}", std::move(message), position_);
        }
        return false;
    }

    void skip_whitespace() {
        while (position_ < text_.size()) {
            const char c = text_[position_];
            if (c != ' ' && c != '\t' && c != '\n' && c != '\r') {
                return;
            }
            ++position_;
        }
    }

    bool consume(char expected) {
        if (position_ < text_.size() && text_[position_] == expected) {
            ++position_;
            return true;
        }
        return false;
    }

    bool parse_value(Json& out, int depth) {
        if (depth > max_depth) {
            return fail_bool("JSON nesting is too deep");
        }
        if (position_ >= text_.size()) {
            return fail_bool("unexpected end of input");
        }

        switch (text_[position_]) {
        case 'n':
            return parse_literal("null", Json::null(), out);
        case 't':
            return parse_literal("true", Json::boolean(true), out);
        case 'f':
            return parse_literal("false", Json::boolean(false), out);
        case '"': {
            std::string value;
            if (!parse_string(value)) {
                return false;
            }
            out = Json::string(std::move(value));
            return true;
        }
        case '[':
            return parse_array(out, depth);
        case '{':
            return parse_object(out, depth);
        default:
            return parse_number(out);
        }
    }

    bool parse_literal(std::string_view literal, Json value, Json& out) {
        if (text_.substr(position_, literal.size()) != literal) {
            return fail_bool("invalid literal");
        }
        position_ += literal.size();
        out = std::move(value);
        return true;
    }

    bool parse_array(Json& out, int depth) {
        ++position_;
        out = Json::array();
        skip_whitespace();
        if (consume(']')) {
            return true;
        }

        while (true) {
            Json element;
            if (!parse_value(element, depth + 1)) {
                return false;
            }
            out.push(std::move(element));
            skip_whitespace();
            if (consume(']')) {
                return true;
            }
            if (!consume(',')) {
                return fail_bool("expected ',' or ']' in array");
            }
            skip_whitespace();
        }
    }

    bool parse_object(Json& out, int depth) {
        ++position_;
        out = Json::object();
        skip_whitespace();
        if (consume('}')) {
            return true;
        }

        while (true) {
            if (position_ >= text_.size() || text_[position_] != '"') {
                return fail_bool("expected a string key in object");
            }

            std::string key;
            if (!parse_string(key)) {
                return false;
            }
            skip_whitespace();
            if (!consume(':')) {
                return fail_bool("expected ':' after object key");
            }
            skip_whitespace();

            Json value;
            if (!parse_value(value, depth + 1)) {
                return false;
            }
            out.set(std::move(key), std::move(value));
            skip_whitespace();
            if (consume('}')) {
                return true;
            }
            if (!consume(',')) {
                return fail_bool("expected ',' or '}' in object");
            }
            skip_whitespace();
        }
    }

    bool parse_string(std::string& out) {
        ++position_;
        out.clear();

        while (position_ < text_.size()) {
            const char c = text_[position_++];
            if (c == '"') {
                return true;
            }
            if (static_cast<unsigned char>(c) < 0x20U) {
                return fail_bool("unescaped control character in string");
            }
            if (c != '\\') {
                out.push_back(c);
                continue;
            }

            if (position_ >= text_.size()) {
                return fail_bool("unexpected end of string escape");
            }
            const char escape = text_[position_++];
            switch (escape) {
            case '"':
                out.push_back('"');
                break;
            case '\\':
                out.push_back('\\');
                break;
            case '/':
                out.push_back('/');
                break;
            case 'b':
                out.push_back('\b');
                break;
            case 'f':
                out.push_back('\f');
                break;
            case 'n':
                out.push_back('\n');
                break;
            case 'r':
                out.push_back('\r');
                break;
            case 't':
                out.push_back('\t');
                break;
            case 'u': {
                std::uint32_t codepoint = 0;
                if (!parse_hex4(codepoint)) {
                    return false;
                }

                if (codepoint >= 0xD800U && codepoint <= 0xDBFFU) {
                    if (position_ + 2 > text_.size() || text_[position_] != '\\' ||
                        text_[position_ + 1] != 'u') {
                        return fail_bool("unpaired high surrogate in string");
                    }
                    position_ += 2;
                    std::uint32_t low = 0;
                    if (!parse_hex4(low)) {
                        return false;
                    }
                    if (low < 0xDC00U || low > 0xDFFFU) {
                        return fail_bool("invalid low surrogate in string");
                    }
                    codepoint = 0x10000U + ((codepoint - 0xD800U) << 10U) + (low - 0xDC00U);
                } else if (codepoint >= 0xDC00U && codepoint <= 0xDFFFU) {
                    return fail_bool("unpaired low surrogate in string");
                }

                append_utf8(out, codepoint);
                break;
            }
            default:
                return fail_bool("unknown escape in string");
            }
        }

        return fail_bool("unterminated string");
    }

    bool parse_hex4(std::uint32_t& out) {
        if (position_ + 4 > text_.size()) {
            return fail_bool("truncated unicode escape");
        }
        out = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = text_[position_ + static_cast<std::size_t>(i)];
            if (!is_hex_digit(c)) {
                return fail_bool("invalid unicode escape");
            }
            out = (out << 4U) | hex_value(c);
        }
        position_ += 4;
        return true;
    }

    bool parse_number(Json& out) {
        const std::size_t start = position_;

        if (consume('-') && position_ >= text_.size()) {
            return fail_bool("truncated number");
        }
        if (position_ < text_.size() && text_[position_] == '0') {
            ++position_;
        } else if (position_ < text_.size() && text_[position_] >= '1' && text_[position_] <= '9') {
            while (position_ < text_.size() && text_[position_] >= '0' && text_[position_] <= '9') {
                ++position_;
            }
        } else {
            return fail_bool("invalid number");
        }

        if (consume('.')) {
            const std::size_t digits = position_;
            while (position_ < text_.size() && text_[position_] >= '0' && text_[position_] <= '9') {
                ++position_;
            }
            if (position_ == digits) {
                return fail_bool("expected digits after decimal point");
            }
        }

        if (position_ < text_.size() && (text_[position_] == 'e' || text_[position_] == 'E')) {
            ++position_;
            if (position_ < text_.size() && (text_[position_] == '+' || text_[position_] == '-')) {
                ++position_;
            }
            const std::size_t digits = position_;
            while (position_ < text_.size() && text_[position_] >= '0' && text_[position_] <= '9') {
                ++position_;
            }
            if (position_ == digits) {
                return fail_bool("expected digits in exponent");
            }
        }

        const std::string_view slice = text_.substr(start, position_ - start);
        const std::string copy(slice);
        char* end = nullptr;
        const double value = std::strtod(copy.c_str(), &end);
        if (end != copy.c_str() + copy.size() || !std::isfinite(value)) {
            return fail_bool("number is out of range");
        }

        out = Json::number(value);
        return true;
    }

    std::string_view text_;
    std::size_t position_ = 0;
    std::string error_;
};

void append_escaped(std::string& out, std::string_view value) {
    out.push_back('"');
    for (const char c : value) {
        const auto byte = static_cast<unsigned char>(c);
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\b':
            out += "\\b";
            break;
        case '\f':
            out += "\\f";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (byte < 0x20U) {
                out += std::format("\\u{:04x}", static_cast<unsigned>(byte));
            } else {
                out.push_back(c);
            }
            break;
        }
    }
    out.push_back('"');
}

void append_number(std::string& out, double value) {
    if (!std::isfinite(value)) {
        out += "null";
        return;
    }

    if (value == std::floor(value) && std::abs(value) <= 9007199254740992.0) {
        out += std::format("{:.0f}", value);
        return;
    }

    out += std::format("{}", value);
}

void append_serialized(std::string& out, const Json& value) {
    switch (value.kind()) {
    case Json::Kind::Null:
        out += "null";
        break;
    case Json::Kind::Bool:
        out += value.as_bool() ? "true" : "false";
        break;
    case Json::Kind::Number:
        append_number(out, value.as_number());
        break;
    case Json::Kind::String:
        append_escaped(out, value.as_string());
        break;
    case Json::Kind::Array: {
        out.push_back('[');
        bool first = true;
        for (const Json& element : value.elements()) {
            if (!first) {
                out.push_back(',');
            }
            first = false;
            append_serialized(out, element);
        }
        out.push_back(']');
        break;
    }
    case Json::Kind::Object: {
        out.push_back('{');
        bool first = true;
        for (std::size_t i = 0; i < value.keys().size(); ++i) {
            if (!first) {
                out.push_back(',');
            }
            first = false;
            append_escaped(out, value.keys()[i]);
            out.push_back(':');
            append_serialized(out, value.values()[i]);
        }
        out.push_back('}');
        break;
    }
    }
}

}

Json Json::null() {
    return Json{};
}

Json Json::boolean(bool value) {
    Json result;
    result.kind_ = Kind::Bool;
    result.boolean_ = value;
    return result;
}

Json Json::number(double value) {
    Json result;
    result.kind_ = Kind::Number;
    result.number_ = value;
    return result;
}

Json Json::integer(std::int64_t value) {
    return number(static_cast<double>(value));
}

Json Json::string(std::string value) {
    Json result;
    result.kind_ = Kind::String;
    result.string_ = std::move(value);
    return result;
}

Json Json::array() {
    Json result;
    result.kind_ = Kind::Array;
    return result;
}

Json Json::object() {
    Json result;
    result.kind_ = Kind::Object;
    return result;
}

bool Json::as_bool(bool fallback) const {
    return kind_ == Kind::Bool ? boolean_ : fallback;
}

double Json::as_number(double fallback) const {
    return kind_ == Kind::Number ? number_ : fallback;
}

std::int64_t Json::as_integer(std::int64_t fallback) const {
    if (kind_ != Kind::Number) {
        return fallback;
    }
    if (number_ > static_cast<double>(std::numeric_limits<std::int64_t>::max()) ||
        number_ < static_cast<double>(std::numeric_limits<std::int64_t>::min())) {
        return fallback;
    }
    return static_cast<std::int64_t>(number_);
}

const Json* Json::find(std::string_view key) const {
    if (kind_ != Kind::Object) {
        return nullptr;
    }
    for (std::size_t i = 0; i < keys_.size(); ++i) {
        if (keys_[i] == key) {
            return &values_[i];
        }
    }
    return nullptr;
}

Json& Json::set(std::string key, Json value) {
    if (kind_ != Kind::Object) {
        kind_ = Kind::Object;
        keys_.clear();
        values_.clear();
    }
    for (std::size_t i = 0; i < keys_.size(); ++i) {
        if (keys_[i] == key) {
            values_[i] = std::move(value);
            return *this;
        }
    }
    keys_.push_back(std::move(key));
    values_.push_back(std::move(value));
    return *this;
}

Json& Json::push(Json value) {
    if (kind_ != Kind::Array) {
        kind_ = Kind::Array;
        elements_.clear();
    }
    elements_.push_back(std::move(value));
    return *this;
}

std::expected<Json, std::string> parse_json(std::string_view text) {
    return Parser(text).run();
}

std::string serialize_json(const Json& value) {
    std::string out;
    append_serialized(out, value);
    return out;
}

}
