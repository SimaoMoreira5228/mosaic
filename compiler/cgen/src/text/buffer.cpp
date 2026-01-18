#include "text/buffer.hpp"

#include <charconv>
#include <cmath>
#include <cstdint>

namespace mosaic::cgen {

namespace {

constexpr std::string_view octal_digits = "01234567";

bool is_identifier_byte(char value) {
    const bool letter = (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z');
    return letter || (value >= '0' && value <= '9') || value == '_';
}

}

void Buffer::quoted(std::string_view bytes) {
    text_.push_back('"');

    for (const char raw : bytes) {
        const auto value = static_cast<unsigned char>(raw);
        const bool printable = value >= 0x20 && value < 0x7F;

        if (printable && raw != '"' && raw != '\\' && raw != '?') {
            text_.push_back(raw);
            continue;
        }

        text_.push_back('\\');
        text_.push_back(octal_digits[(value >> 6U) & 7U]);
        text_.push_back(octal_digits[(value >> 3U) & 7U]);
        text_.push_back(octal_digits[value & 7U]);
    }

    text_.push_back('"');
}

void Buffer::identifier(std::string_view name) {
    for (const char value : name) {
        text_.push_back(is_identifier_byte(value) ? value : '_');
    }
}

void Buffer::float_literal(double value, bool single) {
    if (std::isnan(value)) {
        text_ += single ? "((float)NAN)" : "((double)NAN)";
        return;
    }

    if (std::isinf(value)) {
        text_ += std::signbit(value) ? "(-" : "(";
        text_ += single ? "(float)INFINITY)" : "(double)INFINITY)";
        return;
    }

    char digits[48];
    const auto result =
        std::to_chars(digits, digits + sizeof digits, value, std::chars_format::hex);

    text_ += single ? "((float)(" : "(";
    std::string_view body(digits, static_cast<std::size_t>(result.ptr - digits));
    if (!body.empty() && body.front() == '-') {
        text_.push_back('-');
        body.remove_prefix(1);
    }

    text_ += "0x";
    text_ += body;
    text_ += single ? "))" : ")";
}

}
