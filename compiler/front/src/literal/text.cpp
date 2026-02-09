#include "literal/text.hpp"

#include <algorithm>
#include <cstddef>

#include "utf8.hpp"

namespace mosaic::front {

namespace {

constexpr std::uint32_t max_scalar = 0x10FFFF;
constexpr std::uint32_t surrogate_first = 0xD800;
constexpr std::uint32_t surrogate_last = 0xDFFF;
constexpr std::uint32_t max_ascii = 0x7F;
constexpr std::size_t max_unicode_digits = 6;

int hex_value(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

bool is_scalar(std::uint32_t value) {
    return value <= max_scalar && (value < surrogate_first || value > surrogate_last);
}

std::size_t sequence_length(char lead) {
    const std::size_t length = base::utf8_sequence_length(static_cast<unsigned char>(lead));
    return std::max<std::size_t>(length, 1);
}

std::uint32_t decode_hex_escape(std::string_view text, std::size_t& pos) {
    if (pos + 1 >= text.size()) {
        pos = text.size();
        return replacement_scalar;
    }

    const int high = hex_value(text[pos]);
    const int low = hex_value(text[pos + 1]);
    pos += 2;

    if (high < 0 || low < 0) {
        return replacement_scalar;
    }

    const auto value = static_cast<std::uint32_t>(high * 16 + low);
    return value <= max_ascii ? value : replacement_scalar;
}

std::uint32_t decode_unicode_escape(std::string_view text, std::size_t& pos) {
    if (pos >= text.size() || text[pos] != '{') {
        return replacement_scalar;
    }
    ++pos;

    std::uint32_t value = 0;
    std::size_t digits = 0;
    while (pos < text.size() && hex_value(text[pos]) >= 0) {
        if (digits < max_unicode_digits) {
            value = value * 16 + static_cast<std::uint32_t>(hex_value(text[pos]));
        }
        ++digits;
        ++pos;
    }

    if (pos >= text.size() || text[pos] != '}') {
        return replacement_scalar;
    }
    ++pos;

    const bool valid = digits > 0 && digits <= max_unicode_digits && is_scalar(value);
    return valid ? value : replacement_scalar;
}

std::uint32_t decode_escape(std::string_view text, std::size_t& pos) {
    if (pos >= text.size()) {
        return replacement_scalar;
    }

    const char kind = text[pos];
    ++pos;

    if (kind >= '0' && kind <= '7') {
        std::uint32_t value = static_cast<std::uint32_t>(kind - '0');
        std::size_t digits = 1;
        while (digits < 3 && pos < text.size() && text[pos] >= '0' && text[pos] <= '7') {
            value = value * 8 + static_cast<std::uint32_t>(text[pos] - '0');
            ++pos;
            ++digits;
        }
        return value;
    }

    switch (kind) {
    case 'n':
        return '\n';
    case 'r':
        return '\r';
    case 't':
        return '\t';
    case 'a':
        return '\a';
    case 'b':
        return '\b';
    case 'f':
        return '\f';
    case 'v':
        return '\v';
    case '?':
        return '?';
    case '\\':
        return '\\';
    case '"':
        return '"';
    case '\'':
        return '\'';
    case 'x':
        return decode_hex_escape(text, pos);
    case 'u':
        return decode_unicode_escape(text, pos);
    default:
        pos = std::min(text.size(), pos + sequence_length(kind) - 1);
        return replacement_scalar;
    }
}

std::string_view unquote(std::string_view text, char quote) {
    if (text.empty() || text.front() != quote) {
        return text;
    }

    text.remove_prefix(1);
    if (!text.empty() && text.back() == quote) {
        text.remove_suffix(1);
    }
    return text;
}

std::uint32_t decode_utf8_scalar(std::string_view text) {
    const auto lead = static_cast<unsigned char>(text[0]);
    const std::size_t length = sequence_length(text[0]);
    if (length == 1 || length > text.size()) {
        return lead < 0x80 ? lead : replacement_scalar;
    }

    std::uint32_t value = lead & (0xFFU >> (length + 1));
    for (std::size_t i = 1; i < length; ++i) {
        value = (value << 6) | (static_cast<unsigned char>(text[i]) & 0x3FU);
    }

    return is_scalar(value) ? value : replacement_scalar;
}

}

void append_utf8(std::string& out, std::uint32_t scalar) {
    if (!is_scalar(scalar)) {
        scalar = replacement_scalar;
    }

    if (scalar < 0x80) {
        out += static_cast<char>(scalar);
    } else if (scalar < 0x800) {
        out += static_cast<char>(0xC0 | (scalar >> 6));
        out += static_cast<char>(0x80 | (scalar & 0x3F));
    } else if (scalar < 0x10000) {
        out += static_cast<char>(0xE0 | (scalar >> 12));
        out += static_cast<char>(0x80 | ((scalar >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (scalar & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (scalar >> 18));
        out += static_cast<char>(0x80 | ((scalar >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((scalar >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (scalar & 0x3F));
    }
}

void decode_string(std::string_view text, std::string& out) {
    const std::string_view body = unquote(text, '"');

    std::size_t pos = 0;
    while (pos < body.size()) {
        if (body[pos] == '\\') {
            ++pos;
            append_utf8(out, decode_escape(body, pos));
            continue;
        }

        const std::size_t take = std::min(sequence_length(body[pos]), body.size() - pos);
        out.append(body.substr(pos, take));
        pos += take;
    }
}

std::uint32_t decode_char(std::string_view text) {
    const std::string_view body = unquote(text, '\'');
    if (body.empty()) {
        return replacement_scalar;
    }

    if (body[0] == '\\') {
        std::size_t pos = 1;
        return decode_escape(body, pos);
    }

    return decode_utf8_scalar(body);
}

}
