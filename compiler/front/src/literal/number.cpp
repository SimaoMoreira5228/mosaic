#include "literal/number.hpp"

#include <array>
#include <charconv>
#include <cstddef>
#include <limits>
#include <string>
#include <system_error>
#include <utility>

namespace mosaic::front {

namespace {

constexpr std::size_t stack_digits = 128;

struct SuffixName {
    std::string_view text;
    LiteralSuffix suffix;
};

constexpr std::array<SuffixName, 12> suffix_names{{
    {"i8", LiteralSuffix::I8},
    {"i16", LiteralSuffix::I16},
    {"i32", LiteralSuffix::I32},
    {"i64", LiteralSuffix::I64},
    {"isize", LiteralSuffix::Isize},
    {"u8", LiteralSuffix::U8},
    {"u16", LiteralSuffix::U16},
    {"u32", LiteralSuffix::U32},
    {"u64", LiteralSuffix::U64},
    {"usize", LiteralSuffix::Usize},
    {"f32", LiteralSuffix::F32},
    {"f64", LiteralSuffix::F64},
}};

LiteralSuffix suffix_from(std::string_view text) {
    for (const SuffixName& entry : suffix_names) {
        if (entry.text == text) {
            return entry.suffix;
        }
    }
    return LiteralSuffix::None;
}

int digit_value(char c) {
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

bool has_radix_prefix(std::string_view text) {
    if (text.size() < 2 || text[0] != '0') {
        return false;
    }
    return text[1] == 'x' || text[1] == 'b' || text[1] == 'o';
}

unsigned radix_of(char marker) {
    switch (marker) {
    case 'x':
        return 16;
    case 'b':
        return 2;
    case 'o':
        return 8;
    default:
        return 10;
    }
}

bool is_float_body(char c) {
    return (c >= '0' && c <= '9') || c == '_' || c == '.' || c == 'e' || c == 'E' || c == '+' ||
        c == '-';
}

template <typename T> std::pair<T, bool> parse_real(const char* first, const char* last) {
    T value{};
    const auto result = std::from_chars(first, last, value);
    return {value, result.ec == std::errc{}};
}

}

DecodedInteger decode_integer(std::string_view text) {
    DecodedInteger decoded;

    unsigned radix = 10;
    std::size_t pos = 0;
    if (has_radix_prefix(text)) {
        radix = radix_of(text[1]);
        pos = 2;
    }

    constexpr std::uint64_t limit = std::numeric_limits<std::uint64_t>::max();
    for (; pos < text.size(); ++pos) {
        const char c = text[pos];
        if (c == '_') {
            continue;
        }

        const int digit = digit_value(c);
        if (digit < 0 || static_cast<unsigned>(digit) >= radix) {
            break;
        }

        const auto addend = static_cast<std::uint64_t>(digit);
        if (decoded.value > (limit - addend) / radix) {
            decoded.error = NumberError::Overflow;
            decoded.value = 0;
            continue;
        }

        if (decoded.error == NumberError::None) {
            decoded.value = decoded.value * radix + addend;
        }
    }

    decoded.suffix = suffix_from(text.substr(pos));
    return decoded;
}

DecodedFloat decode_float(std::string_view text) {
    DecodedFloat decoded;

    if (has_radix_prefix(text)) {
        const DecodedInteger integer = decode_integer(text);
        decoded.value = static_cast<double>(integer.value);
        decoded.suffix = integer.suffix;
        decoded.error = integer.error;
        return decoded;
    }

    std::size_t body_end = 0;
    while (body_end < text.size() && is_float_body(text[body_end])) {
        ++body_end;
    }
    decoded.suffix = suffix_from(text.substr(body_end));

    std::array<char, stack_digits> stack;
    std::string heap;
    char* data = stack.data();
    if (body_end > stack_digits) {
        heap.resize(body_end);
        data = heap.data();
    }

    std::size_t length = 0;
    for (std::size_t i = 0; i < body_end; ++i) {
        if (text[i] != '_') {
            data[length++] = text[i];
        }
    }

    if (decoded.suffix == LiteralSuffix::F32) {
        const auto [value, ok] = parse_real<float>(data, data + length);
        decoded.value = static_cast<double>(value);
        decoded.error = ok ? NumberError::None : NumberError::OutOfRange;
        return decoded;
    }

    const auto [value, ok] = parse_real<double>(data, data + length);
    decoded.value = value;
    decoded.error = ok ? NumberError::None : NumberError::OutOfRange;
    return decoded;
}

}
