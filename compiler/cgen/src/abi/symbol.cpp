#include "abi/symbol.hpp"

#include <algorithm>
#include <format>
#include <limits>
#include <utility>
#include <vector>

namespace mosaic::cgen {

namespace {

bool is_word(char character) {
    return (character >= '0' && character <= '9') || (character >= 'a' && character <= 'z') ||
        (character >= 'A' && character <= 'Z') || character == '_';
}

bool is_digit(char character) {
    return character >= '0' && character <= '9';
}

bool is_hex(char character) {
    return is_digit(character) || (character >= 'a' && character <= 'f') ||
        (character >= 'A' && character <= 'F');
}

bool valid_token(std::string_view token) {
    return !token.empty() && std::ranges::all_of(token, is_word);
}

bool valid_hash(std::string_view hash) {
    return hash.size() == 16 && std::ranges::all_of(hash, is_hex);
}

std::string sanitize(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const char character : text) {
        out.push_back(is_word(character) ? character : '_');
    }
    return out;
}

std::vector<std::string_view> module_segments(std::string_view path) {
    if (path.empty()) {
        return {std::string_view("internal")};
    }

    std::vector<std::string_view> segments;
    while (true) {
        const std::size_t dot = path.find('.');
        const std::string_view segment = path.substr(0, dot);
        if (!segment.empty()) {
            segments.push_back(segment);
        }
        if (dot == std::string_view::npos) {
            break;
        }
        path.remove_prefix(dot + 1);
    }

    if (segments.empty()) {
        segments.push_back(std::string_view("internal"));
    }
    return segments;
}

void append_field(std::string& out, std::string_view field) {
    out += std::to_string(field.size());
    out += '_';
    out += field;
}

bool read_number(std::string_view& rest, std::uint64_t& value) {
    std::size_t digits = 0;
    while (digits < rest.size() && is_digit(rest[digits])) {
        ++digits;
    }
    if (digits == 0) {
        return false;
    }

    value = 0;
    for (std::size_t index = 0; index < digits; ++index) {
        const std::uint64_t digit = static_cast<std::uint64_t>(rest[index] - '0');
        if (value > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) {
            return false;
        }
        value = value * 10 + digit;
    }
    rest.remove_prefix(digits);
    return true;
}

bool read_field(std::string_view& rest, std::string_view& field) {
    std::uint64_t length = 0;
    if (!read_number(rest, length)) {
        return false;
    }
    if (rest.empty() || rest.front() != '_') {
        return false;
    }
    rest.remove_prefix(1);

    if (length == 0 || length > rest.size()) {
        return false;
    }
    field = rest.substr(0, static_cast<std::size_t>(length));
    rest.remove_prefix(static_cast<std::size_t>(length));
    return valid_token(field);
}

bool read_hash(std::string_view& rest, std::string& hash) {
    const std::size_t end = rest.find('_');
    const std::string_view token = end == std::string_view::npos ? rest : rest.substr(0, end);
    if (!valid_hash(token)) {
        return false;
    }
    hash.assign(token);
    if (end == std::string_view::npos) {
        rest = {};
    } else {
        rest.remove_prefix(end);
    }
    return true;
}

bool only_digits(std::string_view text) {
    return !text.empty() && std::ranges::all_of(text, is_digit);
}

}

std::string mangle_function_symbol(
    std::string_view module_path,
    std::string_view name,
    std::uint64_t signature_hash,
    std::uint64_t substitution_hash
) {
    const std::vector<std::string_view> segments = module_segments(module_path);

    std::string symbol = "_M";
    symbol += std::to_string(segments.size());
    symbol += '_';
    for (const std::string_view segment : segments) {
        append_field(symbol, sanitize(segment));
    }
    append_field(symbol, sanitize(name));
    symbol += '_';
    symbol += std::format("{:016x}", signature_hash);
    symbol += '_';
    symbol += std::format("{:016x}", substitution_hash);
    return symbol;
}

std::optional<DemangledSymbol> demangle_symbol(std::string_view symbol) {
    if (!symbol.starts_with("_M")) {
        return std::nullopt;
    }
    std::string_view rest = symbol.substr(2);

    std::uint64_t count = 0;
    if (!read_number(rest, count) || count == 0 || count > 1024) {
        return std::nullopt;
    }
    if (rest.empty() || rest.front() != '_') {
        return std::nullopt;
    }
    rest.remove_prefix(1);

    DemangledSymbol demangled;
    for (std::uint64_t index = 0; index < count; ++index) {
        std::string_view segment;
        if (!read_field(rest, segment)) {
            return std::nullopt;
        }
        if (!demangled.module.empty()) {
            demangled.module += "::";
        }
        demangled.module += segment;
    }

    std::string_view name;
    if (!read_field(rest, name)) {
        return std::nullopt;
    }
    demangled.name.assign(name);

    if (rest.empty()) {
        return demangled;
    }

    if (rest.front() != '_') {
        return std::nullopt;
    }
    rest.remove_prefix(1);

    std::string signature;
    if (!read_hash(rest, signature)) {
        return std::nullopt;
    }
    demangled.signature_hash = std::move(signature);

    if (rest.empty() || rest.front() != '_') {
        return std::nullopt;
    }
    rest.remove_prefix(1);

    std::string substitution;
    if (!read_hash(rest, substitution)) {
        return std::nullopt;
    }
    demangled.substitution_hash = std::move(substitution);

    if (!rest.empty()) {
        if (rest.front() != '_' || !only_digits(rest.substr(1))) {
            return std::nullopt;
        }
    }

    return demangled;
}

}
