#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "contract.hpp"

namespace mosaic::c_contract {

enum class TokenKind : std::uint8_t {
    Ident,
    String,
    Integer,
    LBrace,
    RBrace,
    LParen,
    RParen,
    Colon,
    Semi,
    Comma,
    Eq,
    EqEq,
    NotEq,
    Lt,
    Le,
    Gt,
    Ge,
    AndAnd,
    OrOr,
    Bang,
    Star,
    End,
};

struct Token {
    TokenKind kind = TokenKind::End;
    std::string text;
    long long integer = 0;
    std::uint32_t offset = 0;
    std::uint32_t length = 0;
    std::uint32_t line = 1;
    std::uint32_t column = 1;
};

void add_diagnostic(
    std::vector<Diagnostic>& diagnostics,
    Diagnostic::Severity severity,
    std::string code,
    std::string_view file,
    std::uint32_t offset,
    std::uint32_t length,
    std::uint32_t line,
    std::uint32_t column,
    std::string message
);

class Lexer {
  public:
    Lexer(std::string_view file, std::string_view text, std::vector<Diagnostic>& diagnostics);

    std::vector<Token> run();

  private:
    void advance();
    Token identifier();
    Token integer();
    std::optional<Token> string();
    Token symbol();

    std::string_view file_;
    std::string_view text_;
    std::vector<Diagnostic>& diagnostics_;
    std::size_t index_ = 0;
    std::uint32_t line_ = 1;
    std::uint32_t column_ = 1;
};

}
