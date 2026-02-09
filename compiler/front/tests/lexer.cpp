#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <vector>

#include "diagnostics.hpp"
#include "lexer/lexer.hpp"

namespace mosaic::front {

namespace {

struct Lexed {
    std::vector<Token> tokens;
    base::Diagnostics diagnostics;
    std::string text;

    [[nodiscard]] std::vector<TokenKind> kinds() const {
        std::vector<TokenKind> result;
        result.reserve(tokens.size());
        for (const Token& token : tokens) {
            result.push_back(token.kind);
        }
        return result;
    }

    [[nodiscard]] std::string_view spelling(std::size_t index) const {
        const Token& token = tokens.at(index);
        return std::string_view(text).substr(token.start, token.length);
    }

    [[nodiscard]] std::string first_error_code() const {
        if (diagnostics.all().empty()) {
            return {};
        }
        return std::string(diagnostics.all().front().code);
    }
};

Lexed lex(std::string text) {
    Lexed result;
    result.text = std::move(text);
    result.tokens = tokenize(base::FileId{0}, result.text, result.diagnostics);
    return result;
}

using K = TokenKind;

}

TEST(Lexer, EmptyInputYieldsOnlyEndOfFile) {
    const auto lexed = lex("");

    EXPECT_EQ(lexed.kinds(), std::vector<K>{K::EndOfFile});
    EXPECT_FALSE(lexed.diagnostics.has_errors());
}

TEST(Lexer, SeparatesKeywordsFromIdentifiers) {
    const auto lexed = lex("let letter var variable fn self selfish");

    const std::vector<K> expected{
        K::Let,
        K::Identifier,
        K::Var,
        K::Identifier,
        K::Fn,
        K::SelfValue,
        K::Identifier,
        K::EndOfFile,
    };
    EXPECT_EQ(lexed.kinds(), expected);
}

TEST(Lexer, LexesDeclarationFromWhitepaper) {
    const auto lexed = lex("pub fn length(&self) -> f32 { return x; }");

    const std::vector<K> expected{
        K::Pub,
        K::Fn,
        K::Identifier,
        K::LeftParen,
        K::Amp,
        K::SelfValue,
        K::RightParen,
        K::Arrow,
        K::Identifier,
        K::LeftBrace,
        K::Return,
        K::Identifier,
        K::Semicolon,
        K::RightBrace,
        K::EndOfFile,
    };
    EXPECT_EQ(lexed.kinds(), expected);
    EXPECT_FALSE(lexed.diagnostics.has_errors());
}

TEST(Lexer, PrefersLongestOperator) {
    const auto lexed = lex("<<= >>= << >> <= >= == != -> => && || += .. .");

    const std::vector<K> expected{
        K::ShiftLeftEqual,
        K::ShiftRightEqual,
        K::ShiftLeft,
        K::ShiftRight,
        K::LessEqual,
        K::GreaterEqual,
        K::EqualEqual,
        K::BangEqual,
        K::Arrow,
        K::FatArrow,
        K::AmpAmp,
        K::PipePipe,
        K::PlusEqual,
        K::DotDot,
        K::Dot,
        K::EndOfFile,
    };
    EXPECT_EQ(lexed.kinds(), expected);
}

TEST(Lexer, SkipsLineAndNestedBlockComments) {
    const auto lexed = lex("a // note\nb /* x /* y */ z */ c");

    const std::vector<K> expected{K::Identifier, K::Identifier, K::Identifier, K::EndOfFile};
    EXPECT_EQ(lexed.kinds(), expected);
    EXPECT_FALSE(lexed.diagnostics.has_errors());
}

TEST(Lexer, ReportsUnterminatedBlockComment) {
    const auto lexed = lex("a /* never closed");

    EXPECT_EQ(lexed.first_error_code(), "E-LEX-UNTERMINATED-COMMENT");
}

TEST(Lexer, LexesIntegerForms) {
    const auto lexed = lex("42 1_000 0xFF_ff 0b1010 0o17 7u8 9usize");

    for (std::size_t i = 0; i < 7; ++i) {
        EXPECT_EQ(lexed.tokens[i].kind, K::Integer) << lexed.spelling(i);
    }
    EXPECT_FALSE(lexed.diagnostics.has_errors());
    EXPECT_EQ(lexed.spelling(2), "0xFF_ff");
}

TEST(Lexer, LexesFloatForms) {
    const auto lexed = lex("1.5 2e10 3.0E-2 4f32 5.5f64");

    for (std::size_t i = 0; i < 5; ++i) {
        EXPECT_EQ(lexed.tokens[i].kind, K::Float) << lexed.spelling(i);
    }
    EXPECT_FALSE(lexed.diagnostics.has_errors());
}

TEST(Lexer, DoesNotTreatRangeOrMethodDotAsFraction) {
    const auto lexed = lex("0..n 1.max");

    const std::vector<K> expected{
        K::Integer,
        K::DotDot,
        K::Identifier,
        K::Integer,
        K::Dot,
        K::Identifier,
        K::EndOfFile,
    };
    EXPECT_EQ(lexed.kinds(), expected);
}

TEST(Lexer, RejectsBadNumbers) {
    EXPECT_EQ(lex("0x").first_error_code(), "E-LEX-NUMBER-DIGITS");
    EXPECT_EQ(lex("0b102").first_error_code(), "E-LEX-NUMBER-DIGIT");
    EXPECT_EQ(lex("0o8").first_error_code(), "E-LEX-NUMBER-DIGIT");
    EXPECT_EQ(lex("12abc").first_error_code(), "E-LEX-NUMBER-SUFFIX");
}

TEST(Lexer, LexesStringsWithEscapes) {
    const auto lexed = lex(R"("hi\n\t\"\\ \x41 \u{1F600} é")");

    EXPECT_EQ(lexed.kinds(), (std::vector<K>{K::String, K::EndOfFile}));
    EXPECT_FALSE(lexed.diagnostics.has_errors());
}

TEST(Lexer, LexesCStringLiterals) {
    const auto lexed = lex("c\"hello\" c\"\"");

    EXPECT_EQ(lexed.kinds(), (std::vector<K>{K::CString, K::CString, K::EndOfFile}));
    EXPECT_EQ(lexed.spelling(0), "c\"hello\"");
    EXPECT_FALSE(lexed.diagnostics.has_errors());
}

TEST(Lexer, ReportsStringProblems) {
    EXPECT_EQ(lex("\"open").first_error_code(), "E-LEX-UNTERMINATED-STRING");
    EXPECT_EQ(lex("\"line\nbreak\"").first_error_code(), "E-LEX-UNTERMINATED-STRING");
    EXPECT_EQ(lex(R"("\q")").first_error_code(), "E-LEX-ESCAPE");
    EXPECT_EQ(lex(R"("\xFF")").first_error_code(), "E-LEX-ESCAPE");
    EXPECT_EQ(lex(R"("\u{D800}")").first_error_code(), "E-LEX-ESCAPE");
    EXPECT_EQ(lex(R"("\u{110000}")").first_error_code(), "E-LEX-ESCAPE");
    EXPECT_EQ(lex(R"("\u41")").first_error_code(), "E-LEX-ESCAPE");
}

TEST(Lexer, DistinguishesCharsFromLabels) {
    const auto lexed = lex("'a' '\\n' '\\u{41}' 'outer 'é'");

    const std::vector<K> expected{
        K::Char,
        K::Char,
        K::Char,
        K::Label,
        K::Char,
        K::EndOfFile,
    };
    EXPECT_EQ(lexed.kinds(), expected);
    EXPECT_FALSE(lexed.diagnostics.has_errors());
    EXPECT_EQ(lexed.spelling(3), "'outer");
}

TEST(Lexer, ReportsCharProblems) {
    EXPECT_EQ(lex("''").first_error_code(), "E-LEX-EMPTY-CHAR");
    EXPECT_EQ(lex("'").first_error_code(), "E-LEX-UNTERMINATED-CHAR");
    EXPECT_EQ(lex("'ab'").first_error_code(), "E-LEX-UNTERMINATED-CHAR");
}

TEST(Lexer, RecoversFromUnexpectedCharacters) {
    const auto lexed = lex("a $ b # é");

    const std::vector<K> expected{
        K::Identifier,
        K::Unknown,
        K::Identifier,
        K::Unknown,
        K::Unknown,
        K::EndOfFile,
    };
    EXPECT_EQ(lexed.kinds(), expected);
    EXPECT_EQ(lexed.diagnostics.error_count(), 3U);
    EXPECT_EQ(lexed.spelling(4), "é");
}

TEST(Lexer, TokensTileTheSourceWithoutOverlap) {
    const auto lexed = lex("module m;\nlet x: i32 = 1 + 2; // tail\n");

    std::uint32_t previous_end = 0;
    for (const Token& token : lexed.tokens) {
        EXPECT_GE(token.start, previous_end);
        previous_end = token.start + token.length;
    }
}

TEST(Lexer, AttributesAndLabels) {
    const auto lexed = lex("@repr(C) 'outer: loop { break 'outer; }");

    EXPECT_EQ(lexed.tokens[0].kind, K::At);
    EXPECT_EQ(lexed.tokens[5].kind, K::Label);
}

TEST(TokenKind, KeywordLookupIsExact) {
    EXPECT_EQ(keyword_kind("errdefer"), K::Errdefer);
    EXPECT_EQ(keyword_kind("Fn"), std::nullopt);
    EXPECT_EQ(keyword_kind(""), std::nullopt);
    EXPECT_EQ(token_kind_name(K::Arrow), "->");
    EXPECT_EQ(token_kind_name(K::EndOfFile), "end of file");
}

}
