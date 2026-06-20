#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

#include "macro/macro_expression.hpp"
#include "translation.hpp"
#include "clang/Lex/MacroInfo.h"
#include "clang/Lex/Token.h"

namespace mosaic::c_import {

namespace {

struct Value {
    std::int64_t number = 0;
    ConstantType type = ConstantType::Int;
};

ConstantType promoted(ConstantType left, ConstantType right) {
    const int a = static_cast<int>(left);
    const int b = static_cast<int>(right);
    const int highest = a > b ? a : b;
    return static_cast<ConstantType>(highest);
}

bool add(Value left, Value right, Value& out) {
    if ((right.number > 0 &&
         left.number > std::numeric_limits<std::int64_t>::max() - right.number) ||
        (right.number < 0 &&
         left.number < std::numeric_limits<std::int64_t>::min() - right.number)) {
        return false;
    }
    out.number = left.number + right.number;
    out.type = promoted(left.type, right.type);
    return true;
}

bool subtract(Value left, Value right, Value& out) {
    if ((right.number < 0 &&
         left.number > std::numeric_limits<std::int64_t>::max() + right.number) ||
        (right.number > 0 &&
         left.number < std::numeric_limits<std::int64_t>::min() + right.number)) {
        return false;
    }
    out.number = left.number - right.number;
    out.type = promoted(left.type, right.type);
    return true;
}

bool multiply(Value left, Value right, Value& out) {
    constexpr std::int64_t maximum = std::numeric_limits<std::int64_t>::max();
    constexpr std::int64_t minimum = std::numeric_limits<std::int64_t>::min();

    if (left.number > 0) {
        if (right.number > 0 && left.number > maximum / right.number) {
            return false;
        }
        if (right.number < 0 && right.number < minimum / left.number) {
            return false;
        }
    } else if (left.number < 0) {
        if (right.number > 0 && left.number < minimum / right.number) {
            return false;
        }
        if (right.number < 0 && left.number < maximum / right.number) {
            return false;
        }
    }

    out.number = left.number * right.number;
    out.type = promoted(left.type, right.type);
    return true;
}

bool numeric(const clang::Token& token, const clang::Preprocessor& preprocessor, Value& out) {
    std::string spelling = preprocessor.getSpelling(token);
    if (spelling.empty()) {
        return false;
    }

    std::size_t end = spelling.size();
    int longs = 0;
    bool is_unsigned = false;
    while (end > 0) {
        const char last =
            static_cast<char>(std::tolower(static_cast<unsigned char>(spelling[end - 1])));
        if (last == 'l') {
            ++longs;
            --end;
            continue;
        }
        if (last == 'u' && !is_unsigned) {
            is_unsigned = true;
            --end;
            continue;
        }
        break;
    }
    if (longs > 2) {
        return false;
    }

    const std::string digits = spelling.substr(0, end);
    if (digits.empty() || digits.find('.') != std::string::npos ||
        digits.find('p') != std::string::npos || digits.find('P') != std::string::npos) {
        return false;
    }

    errno = 0;
    char* parsed = nullptr;
    std::uint64_t bits = 0;
    if (is_unsigned) {
        const unsigned long long value = std::strtoull(digits.c_str(), &parsed, 0);
        if (errno != 0 || parsed == nullptr || *parsed != '\0') {
            return false;
        }
        bits = static_cast<std::uint64_t>(value);
    } else {
        const long long value = std::strtoll(digits.c_str(), &parsed, 0);
        if (errno != 0 || parsed == nullptr || *parsed != '\0' || value < 0) {
            return false;
        }
        bits = static_cast<std::uint64_t>(value);
    }

    out.number = static_cast<std::int64_t>(bits);
    out.type = longs == 2 ? (is_unsigned ? ConstantType::ULongLong : ConstantType::LongLong)
        : longs == 1      ? (is_unsigned ? ConstantType::ULong : ConstantType::Long)
                          : (is_unsigned ? ConstantType::UInt : ConstantType::Int);
    return true;
}

bool unsigned_numeric(
    const clang::Token& token,
    const clang::Preprocessor& preprocessor,
    Value& out
) {
    const std::string spelling = preprocessor.getSpelling(token);
    if (spelling.empty() || spelling.find('.') != std::string::npos) {
        return false;
    }

    errno = 0;
    char* parsed = nullptr;
    const unsigned long long value = std::strtoull(spelling.c_str(), &parsed, 0);
    if (errno != 0 || parsed == nullptr || *parsed != '\0') {
        return false;
    }

    out.number = static_cast<std::int64_t>(static_cast<std::uint64_t>(value));
    return true;
}

std::optional<ConstantType> literal_type(std::string_view name) {
    if (name == "__INT8_C" || name == "__INT16_C" || name == "__INT32_C" || name == "INT8_C" ||
        name == "INT16_C" || name == "INT32_C") {
        return ConstantType::Int;
    }
    if (name == "__INT64_C" || name == "INT64_C") {
        return ConstantType::LongLong;
    }
    if (name == "__UINT8_C" || name == "__UINT16_C" || name == "__UINT32_C" || name == "UINT8_C" ||
        name == "UINT16_C" || name == "UINT32_C") {
        return ConstantType::UInt;
    }
    if (name == "__UINT64_C" || name == "UINT64_C") {
        return ConstantType::ULongLong;
    }
    return std::nullopt;
}

bool character(const std::string& spelling, Value& out) {
    if (spelling.size() < 3 || spelling.front() != '\'' || spelling.back() != '\'') {
        return false;
    }

    const std::string_view inner(spelling.data() + 1, spelling.size() - 2);
    if (inner.empty()) {
        return false;
    }

    std::int64_t value = 0;
    if (inner.front() != '\\') {
        if (inner.size() != 1) {
            return false;
        }
        value = static_cast<unsigned char>(inner.front());
    } else if (inner.size() == 2) {
        switch (inner[1]) {
        case 'n':
            value = '\n';
            break;
        case 'r':
            value = '\r';
            break;
        case 't':
            value = '\t';
            break;
        case 'a':
            value = '\a';
            break;
        case 'b':
            value = '\b';
            break;
        case 'f':
            value = '\f';
            break;
        case 'v':
            value = '\v';
            break;
        case '0':
            value = 0;
            break;
        case '\\':
            value = '\\';
            break;
        case '\'':
            value = '\'';
            break;
        case '"':
            value = '"';
            break;
        default:
            return false;
        }
    } else if (inner.size() >= 3 && (inner[1] == 'x' || inner[1] == 'X')) {
        const std::string hex(inner.substr(2));
        char* parsed = nullptr;
        const unsigned long parsed_value = std::strtoul(hex.c_str(), &parsed, 16);
        if (parsed == nullptr || *parsed != '\0' || parsed_value > 255) {
            return false;
        }
        value = static_cast<std::int64_t>(parsed_value);
    } else {
        return false;
    }

    out.number = value;
    out.type = ConstantType::Int;
    return true;
}

class Expression {
  public:
    Expression(
        const clang::MacroInfo* info,
        const clang::Preprocessor& preprocessor,
        const std::unordered_map<std::string, std::uint64_t>& known,
        const std::unordered_map<std::string, ConstantType>& types
    ) : info_(info), preprocessor_(preprocessor), known_(known), types_(types) {
    }

    std::optional<Value> parse() {
        const std::optional<Value> value = logical_or();
        if (!value || index_ != info_->getNumTokens()) {
            return std::nullopt;
        }
        return value;
    }

  private:
    bool eat(clang::tok::TokenKind kind) {
        if (index_ < info_->getNumTokens() &&
            info_->getReplacementToken(index_).getKind() == kind) {
            ++index_;
            return true;
        }
        return false;
    }

    std::optional<Value> logical_or() {
        std::optional<Value> left = logical_and();
        while (left && eat(clang::tok::pipepipe)) {
            const std::optional<Value> right = logical_and();
            if (!right) {
                return std::nullopt;
            }
            left->number = (left->number != 0 || right->number != 0) ? 1 : 0;
            left->type = ConstantType::Int;
        }
        return left;
    }

    std::optional<Value> logical_and() {
        std::optional<Value> left = bit_or();
        while (left && eat(clang::tok::ampamp)) {
            const std::optional<Value> right = bit_or();
            if (!right) {
                return std::nullopt;
            }
            left->number = (left->number != 0 && right->number != 0) ? 1 : 0;
            left->type = ConstantType::Int;
        }
        return left;
    }

    std::optional<Value> bit_or() {
        std::optional<Value> left = bit_xor();
        while (left && eat(clang::tok::pipe)) {
            const std::optional<Value> right = bit_xor();
            if (!right) {
                return std::nullopt;
            }
            left = Value{
                .number = left->number | right->number,
                .type = promoted(left->type, right->type)
            };
        }
        return left;
    }

    std::optional<Value> bit_xor() {
        std::optional<Value> left = bit_and();
        while (left && eat(clang::tok::caret)) {
            const std::optional<Value> right = bit_and();
            if (!right) {
                return std::nullopt;
            }
            left = Value{
                .number = left->number ^ right->number,
                .type = promoted(left->type, right->type)
            };
        }
        return left;
    }

    std::optional<Value> bit_and() {
        std::optional<Value> left = equality();
        while (left && eat(clang::tok::amp)) {
            const std::optional<Value> right = equality();
            if (!right) {
                return std::nullopt;
            }
            left = Value{
                .number = left->number & right->number,
                .type = promoted(left->type, right->type)
            };
        }
        return left;
    }

    std::optional<Value> equality() {
        std::optional<Value> left = relational();
        while (left) {
            if (eat(clang::tok::equalequal)) {
                const std::optional<Value> right = relational();
                if (!right) {
                    return std::nullopt;
                }
                left = Value{
                    .number = left->number == right->number ? 1 : 0,
                    .type = ConstantType::Int
                };
            } else if (eat(clang::tok::exclaimequal)) {
                const std::optional<Value> right = relational();
                if (!right) {
                    return std::nullopt;
                }
                left = Value{
                    .number = left->number != right->number ? 1 : 0,
                    .type = ConstantType::Int
                };
            } else {
                break;
            }
        }
        return left;
    }

    std::optional<Value> relational() {
        std::optional<Value> left = shift();
        while (left) {
            const clang::tok::TokenKind kind = index_ < info_->getNumTokens()
                ? info_->getReplacementToken(index_).getKind()
                : clang::tok::eof;
            if (kind != clang::tok::less && kind != clang::tok::greater &&
                kind != clang::tok::lessequal && kind != clang::tok::greaterequal) {
                break;
            }
            ++index_;

            const std::optional<Value> right = shift();
            if (!right) {
                return std::nullopt;
            }

            bool result = false;
            if (kind == clang::tok::less) {
                result = left->number < right->number;
            } else if (kind == clang::tok::greater) {
                result = left->number > right->number;
            } else if (kind == clang::tok::lessequal) {
                result = left->number <= right->number;
            } else {
                result = left->number >= right->number;
            }
            left = Value{.number = result ? 1 : 0, .type = ConstantType::Int};
        }
        return left;
    }

    std::optional<Value> shift() {
        std::optional<Value> left = additive();
        while (left) {
            if (eat(clang::tok::lessless)) {
                const std::optional<Value> right = additive();
                if (!right || right->number < 0 || right->number >= 63) {
                    return std::nullopt;
                }
                left = Value{
                    .number = left->number << right->number,
                    .type = promoted(left->type, right->type),
                };
            } else if (eat(clang::tok::greatergreater)) {
                const std::optional<Value> right = additive();
                if (!right || right->number < 0 || right->number >= 63) {
                    return std::nullopt;
                }
                left = Value{
                    .number = left->number >> right->number,
                    .type = promoted(left->type, right->type),
                };
            } else {
                break;
            }
        }
        return left;
    }

    std::optional<Value> additive() {
        std::optional<Value> left = multiplicative();
        while (left) {
            if (eat(clang::tok::plus)) {
                const std::optional<Value> right = multiplicative();
                if (!right) {
                    return std::nullopt;
                }
                Value combined;
                if (!add(*left, *right, combined)) {
                    return std::nullopt;
                }
                left = combined;
            } else if (eat(clang::tok::minus)) {
                const std::optional<Value> right = multiplicative();
                if (!right) {
                    return std::nullopt;
                }
                Value combined;
                if (!subtract(*left, *right, combined)) {
                    return std::nullopt;
                }
                left = combined;
            } else {
                break;
            }
        }
        return left;
    }

    std::optional<Value> multiplicative() {
        std::optional<Value> left = unary();
        while (left) {
            const clang::tok::TokenKind kind = index_ < info_->getNumTokens()
                ? info_->getReplacementToken(index_).getKind()
                : clang::tok::eof;
            if (kind != clang::tok::star && kind != clang::tok::slash &&
                kind != clang::tok::percent) {
                break;
            }
            ++index_;

            const std::optional<Value> right = unary();
            if (!right) {
                return std::nullopt;
            }

            if (kind == clang::tok::star) {
                Value combined;
                if (!multiply(*left, *right, combined)) {
                    return std::nullopt;
                }
                left = combined;
            } else {
                if (right->number == 0) {
                    return std::nullopt;
                }
                if (kind == clang::tok::slash &&
                    left->number == std::numeric_limits<std::int64_t>::min() &&
                    right->number == -1) {
                    return std::nullopt;
                }
                left = Value{
                    .number = kind == clang::tok::slash ? left->number / right->number
                                                        : left->number % right->number,
                    .type = promoted(left->type, right->type),
                };
            }
        }
        return left;
    }

    std::optional<Value> unary() {
        if (kind_at(index_) == clang::tok::l_paren) {
            const unsigned saved = index_;
            ++index_;

            ConstantType width = ConstantType::Int;
            bool saw_type = false;
            bool valid = true;

            while (index_ < info_->getNumTokens()) {
                const clang::Token& token = info_->getReplacementToken(index_);
                if (token.getIdentifierInfo() == nullptr) {
                    break;
                }

                const std::string name = preprocessor_.getSpelling(token);
                const auto found = types_.find(name);
                if (found != types_.end()) {
                    width = promoted(width, found->second);
                    saw_type = true;
                    ++index_;
                    continue;
                }
                if (name == "const" || name == "volatile" || name == "signed" ||
                    name == "unsigned") {
                    ++index_;
                    continue;
                }
                valid = false;
                break;
            }

            if (valid && saw_type && eat(clang::tok::r_paren) && starts_expression()) {
                std::optional<Value> inner = unary();
                if (!inner) {
                    return std::nullopt;
                }
                inner->type = width;
                return inner;
            }
            index_ = saved;
        }

        if (eat(clang::tok::plus)) {
            return unary();
        }
        if (eat(clang::tok::minus)) {
            const std::optional<Value> inner = unary();
            if (!inner || inner->number == std::numeric_limits<std::int64_t>::min()) {
                return std::nullopt;
            }
            return Value{.number = -inner->number, .type = inner->type};
        }
        if (eat(clang::tok::tilde)) {
            const std::optional<Value> inner = unary();
            if (!inner) {
                return std::nullopt;
            }
            return Value{.number = ~inner->number, .type = inner->type};
        }
        if (eat(clang::tok::exclaim)) {
            const std::optional<Value> inner = unary();
            if (!inner) {
                return std::nullopt;
            }
            return Value{.number = inner->number == 0 ? 1 : 0, .type = ConstantType::Int};
        }
        return primary();
    }

    std::optional<Value> primary() {
        if (eat(clang::tok::l_paren)) {
            std::optional<Value> inner = logical_or();
            if (!inner || !eat(clang::tok::r_paren)) {
                return std::nullopt;
            }
            return inner;
        }

        if (index_ >= info_->getNumTokens()) {
            return std::nullopt;
        }

        const clang::Token& token = info_->getReplacementToken(index_);
        if (token.getKind() == clang::tok::numeric_constant) {
            ++index_;
            Value value;
            if (!numeric(token, preprocessor_, value)) {
                return std::nullopt;
            }
            return value;
        }
        if (token.getKind() == clang::tok::char_constant) {
            ++index_;
            Value value;
            if (!character(preprocessor_.getSpelling(token), value)) {
                return std::nullopt;
            }
            return value;
        }
        if (token.getKind() == clang::tok::identifier && token.getIdentifierInfo() != nullptr) {
            const std::string name = token.getIdentifierInfo()->getName().str();

            if (const std::optional<ConstantType> type = literal_type(name)) {
                ++index_;
                if (!eat(clang::tok::l_paren) || index_ >= info_->getNumTokens()) {
                    return std::nullopt;
                }

                const clang::Token& argument = info_->getReplacementToken(index_);
                if (argument.getKind() != clang::tok::numeric_constant) {
                    return std::nullopt;
                }
                ++index_;

                Value value;
                const bool signed_type = *type == ConstantType::Int ||
                    *type == ConstantType::Long || *type == ConstantType::LongLong;
                const bool parsed = signed_type ? numeric(argument, preprocessor_, value)
                                                : unsigned_numeric(argument, preprocessor_, value);
                if (!parsed || !eat(clang::tok::r_paren)) {
                    return std::nullopt;
                }
                value.type = *type;
                return value;
            }

            const auto found = known_.find(name);
            if (found == known_.end()) {
                return std::nullopt;
            }
            ++index_;
            return Value{
                .number = static_cast<std::int64_t>(found->second),
                .type = ConstantType::Int,
            };
        }
        return std::nullopt;
    }

    [[nodiscard]] clang::tok::TokenKind kind_at(unsigned index) const {
        return index < info_->getNumTokens() ? info_->getReplacementToken(index).getKind()
                                             : clang::tok::eof;
    }

    [[nodiscard]] bool starts_expression() const {
        const clang::tok::TokenKind kind = kind_at(index_);
        return kind == clang::tok::numeric_constant || kind == clang::tok::char_constant ||
            kind == clang::tok::identifier || kind == clang::tok::l_paren ||
            kind == clang::tok::plus || kind == clang::tok::minus || kind == clang::tok::tilde ||
            kind == clang::tok::exclaim;
    }

    const clang::MacroInfo* info_;
    const clang::Preprocessor& preprocessor_;
    const std::unordered_map<std::string, std::uint64_t>& known_;
    const std::unordered_map<std::string, ConstantType>& types_;
    unsigned index_ = 0;
};

}

bool evaluate_constant(
    const clang::MacroInfo* info,
    const clang::Preprocessor& preprocessor,
    const std::unordered_map<std::string, std::uint64_t>& known,
    const std::unordered_map<std::string, ConstantType>& types,
    std::uint64_t& value,
    ConstantType& type
) {
    Expression expression(info, preprocessor, known, types);
    const std::optional<Value> result = expression.parse();
    if (!result) {
        return false;
    }

    value = static_cast<std::uint64_t>(result->number);
    type = result->type;
    return true;
}

}
