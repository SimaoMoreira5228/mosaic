#include "macro/macro_function.hpp"

#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <optional>
#include <string_view>
#include <utility>

#include "names/names.hpp"
#include "clang/Basic/IdentifierTable.h"
#include "clang/Lex/MacroInfo.h"
#include "clang/Lex/Preprocessor.h"
#include "clang/Lex/Token.h"

namespace mosaic::c_import {

namespace {

struct Expr {
    enum class Kind : std::uint8_t {
        Integer,
        Parameter,
        Unary,
        Binary,
        Conditional,
    };

    Kind kind = Kind::Integer;
    bool boolean = false;
    std::string text;
    std::size_t left = 0;
    std::size_t right = 0;
    std::size_t third = 0;
};

bool integer_literal(std::string_view spelling, std::string& out) {
    std::size_t end = spelling.size();
    unsigned longs = 0;
    while (end > 0) {
        const char last = spelling[end - 1];
        if (last == 'u' || last == 'U') {
            return false;
        }
        if (last == 'l' || last == 'L') {
            if (++longs > 2) {
                return false;
            }
            --end;
            continue;
        }
        break;
    }

    if (end == 0 || spelling.front() < '0' || spelling.front() > '9') {
        return false;
    }

    const std::string digits(spelling.substr(0, end));
    errno = 0;
    char* parsed = nullptr;
    const long long value = std::strtoll(digits.c_str(), &parsed, 0);
    if (errno != 0 || parsed == nullptr || *parsed != '\0' ||
        value < std::numeric_limits<std::int64_t>::min() ||
        value > std::numeric_limits<std::int64_t>::max()) {
        return false;
    }

    out = std::to_string(value);
    return true;
}

class Parser {
  public:
    Parser(std::span<const MacroToken> tokens, std::span<const std::string> params) :
        tokens_(tokens), params_(params), counts_(params.size(), 0) {
    }

    bool parse(FunctionMacro& out) {
        const std::optional<std::size_t> root = conditional();
        if (!root || index_ != tokens_.size()) {
            return false;
        }
        for (const unsigned count : counts_) {
            if (count != 1) {
                return false;
            }
        }

        out.params.assign(params_.begin(), params_.end());
        out.returns_bool = nodes_[*root].boolean;
        out.expression.clear();
        out.expression.reserve(tokens_.size() * 6);
        render(*root, out.expression);
        return true;
    }

  private:
    [[nodiscard]] bool at_punct(std::string_view text) const {
        return index_ < tokens_.size() && tokens_[index_].kind == MacroTokenKind::Punctuation &&
            tokens_[index_].text == text;
    }

    bool eat_punct(std::string_view text) {
        if (!at_punct(text)) {
            return false;
        }
        ++index_;
        return true;
    }

    std::size_t add(Expr expr) {
        nodes_.push_back(std::move(expr));
        return nodes_.size() - 1;
    }

    std::optional<std::size_t> binary(
        std::optional<std::size_t> (Parser::*next)(),
        std::span<const std::string_view> operators,
        bool result_boolean,
        bool accept_boolean_operands
    ) {
        std::optional<std::size_t> left = (this->*next)();
        while (left) {
            std::string_view op;
            for (const std::string_view candidate : operators) {
                if (at_punct(candidate)) {
                    op = candidate;
                    break;
                }
            }
            if (op.empty()) {
                break;
            }
            ++index_;

            const std::optional<std::size_t> right = (this->*next)();
            if (!right) {
                return std::nullopt;
            }
            if (!accept_boolean_operands && (nodes_[*left].boolean || nodes_[*right].boolean)) {
                return std::nullopt;
            }

            left =
                add(Expr{
                    .kind = Expr::Kind::Binary,
                    .boolean = result_boolean,
                    .text = std::string(op),
                    .left = *left,
                    .right = *right,
                });
        }
        return left;
    }

    std::optional<std::size_t> conditional() {
        const std::optional<std::size_t> condition = logical_or();
        if (!condition || !at_punct("?")) {
            return condition;
        }
        ++index_;

        const std::optional<std::size_t> then_value = conditional();
        if (!then_value || !eat_punct(":")) {
            return std::nullopt;
        }

        const std::optional<std::size_t> else_value = conditional();
        if (!else_value || nodes_[*then_value].boolean || nodes_[*else_value].boolean) {
            return std::nullopt;
        }

        return add(
            Expr{
                .kind = Expr::Kind::Conditional,
                .text = {},
                .left = *condition,
                .right = *then_value,
                .third = *else_value,
            }
        );
    }

    std::optional<std::size_t> logical_or() {
        static constexpr std::string_view operators[] = {"||"};
        return binary(&Parser::logical_and, operators, true, true);
    }

    std::optional<std::size_t> logical_and() {
        static constexpr std::string_view operators[] = {"&&"};
        return binary(&Parser::bit_or, operators, true, true);
    }

    std::optional<std::size_t> bit_or() {
        static constexpr std::string_view operators[] = {"|"};
        return binary(&Parser::bit_xor, operators, false, false);
    }

    std::optional<std::size_t> bit_xor() {
        static constexpr std::string_view operators[] = {"^"};
        return binary(&Parser::bit_and, operators, false, false);
    }

    std::optional<std::size_t> bit_and() {
        static constexpr std::string_view operators[] = {"&"};
        return binary(&Parser::equality, operators, false, false);
    }

    std::optional<std::size_t> equality() {
        static constexpr std::string_view operators[] = {"==", "!="};
        return binary(&Parser::relational, operators, true, false);
    }

    std::optional<std::size_t> relational() {
        static constexpr std::string_view operators[] = {"<", ">", "<=", ">="};
        return binary(&Parser::shift, operators, true, false);
    }

    std::optional<std::size_t> shift() {
        static constexpr std::string_view operators[] = {"<<", ">>"};
        return binary(&Parser::additive, operators, false, false);
    }

    std::optional<std::size_t> additive() {
        static constexpr std::string_view operators[] = {"+", "-"};
        return binary(&Parser::multiplicative, operators, false, false);
    }

    std::optional<std::size_t> multiplicative() {
        static constexpr std::string_view operators[] = {"*", "/", "%"};
        return binary(&Parser::unary, operators, false, false);
    }

    std::optional<std::size_t> unary() {
        if (eat_punct("-") || eat_punct("~")) {
            const std::string_view op = tokens_[index_ - 1].text;
            const std::optional<std::size_t> operand = unary();
            if (!operand || nodes_[*operand].boolean) {
                return std::nullopt;
            }
            return add(
                Expr{
                    .kind = Expr::Kind::Unary,
                    .text = std::string(op),
                    .left = *operand,
                }
            );
        }
        if (eat_punct("!")) {
            const std::optional<std::size_t> operand = unary();
            if (!operand) {
                return std::nullopt;
            }
            return add(
                Expr{
                    .kind = Expr::Kind::Unary,
                    .boolean = true,
                    .text = "!",
                    .left = *operand,
                }
            );
        }
        return primary();
    }

    std::optional<std::size_t> primary() {
        if (eat_punct("(")) {
            const std::optional<std::size_t> inner = conditional();
            if (!inner || !eat_punct(")")) {
                return std::nullopt;
            }
            return inner;
        }

        if (index_ >= tokens_.size()) {
            return std::nullopt;
        }

        const MacroToken& token = tokens_[index_];
        if (token.kind == MacroTokenKind::Integer) {
            std::string literal;
            if (!integer_literal(token.text, literal)) {
                return std::nullopt;
            }
            ++index_;
            return add(
                Expr{
                    .kind = Expr::Kind::Integer,
                    .text = std::move(literal),
                }
            );
        }
        if (token.kind == MacroTokenKind::Identifier) {
            for (std::size_t i = 0; i < params_.size(); ++i) {
                if (token.text != params_[i]) {
                    continue;
                }
                ++counts_[i];
                ++index_;
                return add(
                    Expr{
                        .kind = Expr::Kind::Parameter,
                        .text = params_[i],
                    }
                );
            }
        }
        return std::nullopt;
    }

    void render_bool(std::size_t index, std::string& out) const {
        if (nodes_[index].boolean) {
            render(index, out);
            return;
        }
        out += '(';
        render(index, out);
        out += " != 0)";
    }

    void render(std::size_t index, std::string& out) const {
        const Expr& node = nodes_[index];
        switch (node.kind) {
        case Expr::Kind::Integer:
        case Expr::Kind::Parameter:
            out += node.text;
            return;
        case Expr::Kind::Unary:
            out += '(';
            out += node.text;
            if (node.boolean) {
                render_bool(node.left, out);
            } else {
                render(node.left, out);
            }
            out += ')';
            return;
        case Expr::Kind::Binary:
            out += '(';
            if (node.boolean && (node.text == "&&" || node.text == "||")) {
                render_bool(node.left, out);
                out += ' ';
                out += node.text;
                out += ' ';
                render_bool(node.right, out);
            } else {
                render(node.left, out);
                out += ' ';
                out += node.text;
                out += ' ';
                render(node.right, out);
            }
            out += ')';
            return;
        case Expr::Kind::Conditional:
            out += "(if ";
            render_bool(node.left, out);
            out += " { ";
            render(node.right, out);
            out += " } else { ";
            render(node.third, out);
            out += " })";
            return;
        }
    }

    std::span<const MacroToken> tokens_;
    std::span<const std::string> params_;
    std::vector<unsigned> counts_;
    std::vector<Expr> nodes_;
    std::size_t index_ = 0;
};

const char* punctuation(clang::tok::TokenKind kind) {
    using Kind = clang::tok::TokenKind;
    switch (kind) {
    case Kind::l_paren:
        return "(";
    case Kind::r_paren:
        return ")";
    case Kind::question:
        return "?";
    case Kind::colon:
        return ":";
    case Kind::pipepipe:
        return "||";
    case Kind::ampamp:
        return "&&";
    case Kind::pipe:
        return "|";
    case Kind::caret:
        return "^";
    case Kind::amp:
        return "&";
    case Kind::equalequal:
        return "==";
    case Kind::exclaimequal:
        return "!=";
    case Kind::less:
        return "<";
    case Kind::greater:
        return ">";
    case Kind::lessequal:
        return "<=";
    case Kind::greaterequal:
        return ">=";
    case Kind::lessless:
        return "<<";
    case Kind::greatergreater:
        return ">>";
    case Kind::plus:
        return "+";
    case Kind::minus:
        return "-";
    case Kind::star:
        return "*";
    case Kind::slash:
        return "/";
    case Kind::percent:
        return "%";
    case Kind::tilde:
        return "~";
    case Kind::exclaim:
        return "!";
    default:
        return nullptr;
    }
}

}

bool translate_function_macro(
    std::span<const MacroToken> tokens,
    std::span<const std::string> params,
    FunctionMacro& out
) {
    for (std::size_t i = 0; i < params.size(); ++i) {
        if (!identifier(params[i]) || listed(params[i])) {
            return false;
        }
        for (std::size_t j = 0; j < i; ++j) {
            if (params[i] == params[j]) {
                return false;
            }
        }
    }

    Parser parser(tokens, params);
    return parser.parse(out);
}

bool translate_function_macro(
    const clang::MacroInfo* info,
    const clang::Preprocessor& preprocessor,
    FunctionMacro& out
) {
    if (info == nullptr || !info->isFunctionLike() || info->isVariadic()) {
        return false;
    }

    std::vector<std::string> params;
    params.reserve(info->getNumParams());
    for (const clang::IdentifierInfo* param : info->params()) {
        params.push_back(param->getName().str());
    }

    std::vector<MacroToken> tokens;
    tokens.reserve(info->getNumTokens());
    for (unsigned i = 0; i < info->getNumTokens(); ++i) {
        const clang::Token& token = info->getReplacementToken(i);
        if (token.getKind() == clang::tok::identifier) {
            const clang::IdentifierInfo* name = token.getIdentifierInfo();
            if (name == nullptr) {
                return false;
            }
            tokens.push_back(
                MacroToken{
                    .kind = MacroTokenKind::Identifier,
                    .text = name->getName().str(),
                }
            );
            continue;
        }
        if (token.getKind() == clang::tok::numeric_constant) {
            tokens.push_back(
                MacroToken{
                    .kind = MacroTokenKind::Integer,
                    .text = preprocessor.getSpelling(token),
                }
            );
            continue;
        }

        const char* spelling = punctuation(token.getKind());
        if (spelling == nullptr) {
            return false;
        }
        tokens.push_back(
            MacroToken{
                .kind = MacroTokenKind::Punctuation,
                .text = spelling,
            }
        );
    }

    return translate_function_macro(tokens, params, out);
}

}
