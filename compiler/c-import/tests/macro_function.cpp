#include <gtest/gtest.h>

#include <array>
#include <string>
#include <string_view>

#include "macro/macro_function.hpp"

namespace mosaic::c_import {

namespace {

MacroToken punct(std::string_view text) {
    return MacroToken{.kind = MacroTokenKind::Punctuation, .text = std::string(text)};
}

MacroToken identifier(std::string_view text) {
    return MacroToken{.kind = MacroTokenKind::Identifier, .text = std::string(text)};
}

MacroToken integer(std::string_view text) {
    return MacroToken{.kind = MacroTokenKind::Integer, .text = std::string(text)};
}

}

TEST(MacroFunction, TranslatesArithmeticWithExplicitParentheses) {
    const std::array tokens = {
        punct("("),
        identifier("x"),
        punct("+"),
        integer("1"),
        punct(")"),
    };
    const std::array<std::string, 1> params = {"x"};

    FunctionMacro macro;
    ASSERT_TRUE(translate_function_macro(tokens, params, macro));
    EXPECT_EQ(macro.expression, "(x + 1)");
    EXPECT_FALSE(macro.returns_bool);
    ASSERT_EQ(macro.params.size(), 1U);
    EXPECT_EQ(macro.params[0], "x");
}

TEST(MacroFunction, KeepsPrecedenceAndNormalizesLiterals) {
    const std::array tokens = {
        identifier("a"),
        punct("+"),
        identifier("b"),
        punct("*"),
        integer("0x10"),
    };
    const std::array<std::string, 2> params = {"a", "b"};

    FunctionMacro macro;
    ASSERT_TRUE(translate_function_macro(tokens, params, macro));
    EXPECT_EQ(macro.expression, "(a + (b * 16))");
    EXPECT_FALSE(macro.returns_bool);
}

TEST(MacroFunction, ComparisonAndLogicalOperatorsReturnBool) {
    const std::array tokens = {
        punct("("),
        identifier("x"),
        punct(">"),
        integer("0"),
        punct(")"),
        punct("&&"),
        punct("("),
        identifier("y"),
        punct("<"),
        integer("10"),
        punct(")"),
    };
    const std::array<std::string, 2> params = {"x", "y"};

    FunctionMacro macro;
    ASSERT_TRUE(translate_function_macro(tokens, params, macro));
    EXPECT_EQ(macro.expression, "((x > 0) && (y < 10))");
    EXPECT_TRUE(macro.returns_bool);
}

TEST(MacroFunction, CoercesIntegerOperandsToBool) {
    const std::array tokens = {
        identifier("a"),
        punct("&&"),
        punct("!"),
        identifier("b"),
    };
    const std::array<std::string, 2> params = {"a", "b"};

    FunctionMacro macro;
    ASSERT_TRUE(translate_function_macro(tokens, params, macro));
    EXPECT_EQ(macro.expression, "((a != 0) && (!(b != 0)))");
    EXPECT_TRUE(macro.returns_bool);
}

TEST(MacroFunction, TranslatesConditionalToIfExpression) {
    const std::array tokens = {
        identifier("c"),
        punct("?"),
        identifier("a"),
        punct(":"),
        identifier("b"),
    };
    const std::array<std::string, 3> params = {"c", "a", "b"};

    FunctionMacro macro;
    ASSERT_TRUE(translate_function_macro(tokens, params, macro));
    EXPECT_EQ(macro.expression, "(if (c != 0) { a } else { b })");
    EXPECT_FALSE(macro.returns_bool);
}

TEST(MacroFunction, RejectsRepeatedParameters) {
    const std::array tokens = {
        punct("("),
        identifier("x"),
        punct("*"),
        identifier("x"),
        punct(")"),
    };
    const std::array<std::string, 1> params = {"x"};

    FunctionMacro macro;
    EXPECT_FALSE(translate_function_macro(tokens, params, macro));
}

TEST(MacroFunction, RejectsFunctionCalls) {
    const std::array tokens = {
        punct("("),
        identifier("f"),
        punct("("),
        identifier("x"),
        punct(")"),
        punct(")"),
    };
    const std::array<std::string, 2> params = {"f", "x"};

    FunctionMacro macro;
    EXPECT_FALSE(translate_function_macro(tokens, params, macro));
}

TEST(MacroFunction, RejectsUnsignedLiteralsAndUnusedParameters) {
    const std::array unsigned_tokens = {
        identifier("x"),
        punct("+"),
        integer("1u"),
    };
    const std::array<std::string, 1> params = {"x"};

    FunctionMacro macro;
    EXPECT_FALSE(translate_function_macro(unsigned_tokens, params, macro));

    const std::array unused_tokens = {integer("7")};
    const std::array<std::string, 1> unused_params = {"x"};
    EXPECT_FALSE(translate_function_macro(unused_tokens, unused_params, macro));
}

TEST(MacroFunction, RejectsBoolOperandsInIntegerExpressions) {
    const std::array tokens = {
        punct("("),
        identifier("a"),
        punct("<"),
        identifier("b"),
        punct(")"),
        punct("+"),
        integer("1"),
    };
    const std::array<std::string, 2> params = {"a", "b"};

    FunctionMacro macro;
    EXPECT_FALSE(translate_function_macro(tokens, params, macro));
}

TEST(MacroFunction, RejectsKeywordParametersAndUnknownOperators) {
    const std::array tokens = {identifier("x")};
    const std::array<std::string, 1> keyword_params = {"if"};

    FunctionMacro macro;
    EXPECT_FALSE(translate_function_macro(tokens, keyword_params, macro));

    const std::array assignment_tokens = {
        identifier("a"),
        punct("="),
        identifier("b"),
    };
    const std::array<std::string, 2> params = {"a", "b"};
    EXPECT_FALSE(translate_function_macro(assignment_tokens, params, macro));
}

}
