#include <gtest/gtest.h>

#include <sstream>
#include <string>

#include "format_fixture.hpp"

namespace mosaic::fmt {

namespace {

std::size_t longest_line(const std::string& text) {
    std::istringstream stream(text);
    std::string line;
    std::size_t longest = 0;
    while (std::getline(stream, line)) {
        longest = std::max(longest, line.size());
    }
    return longest;
}

std::string in_function(const std::string& statement) {
    return "fn f() { " + statement + " }";
}

}

TEST(LongLines, CallArgumentsBreakOnePerLine) {
    const std::string text = format_text(in_function(
        "let total = compute_something_expensive(alpha, beta, gamma_value, delta_value, "
        "epsilon_val, zeta);"
    ));
    EXPECT_EQ(
        text,
        "fn f() {\n    let total = compute_something_expensive(\n        alpha,\n        beta,\n"
        "        gamma_value,\n        delta_value,\n        epsilon_val,\n        zeta,\n    "
        ");\n}\n"
    );
}

TEST(LongLines, InnerGroupsStayFlatWhenTheyFit) {
    const std::string text = format_text(in_function(
        "let nested = outer_function(inner_function_one(argument_number_one, argument_number_two), "
        "inner_function_two(argument_three));"
    ));
    EXPECT_EQ(
        text,
        "fn f() {\n    let nested = outer_function(\n"
        "        inner_function_one(argument_number_one, argument_number_two),\n"
        "        inner_function_two(argument_three),\n    );\n}\n"
    );
}

TEST(LongLines, ParametersBreakWithTrailingComma) {
    const std::string text = format_text(
        "pub fn very_long_function_name_for_testing(first_parameter: FirstParameterType, second: "
        "SecondParameterType) -> Result<A, B> {}"
    );
    EXPECT_EQ(
        text,
        "pub fn very_long_function_name_for_testing(\n    first_parameter: FirstParameterType,\n"
        "    second: SecondParameterType,\n) -> Result<A, B> {}\n"
    );
}

TEST(LongLines, StructLiteralsBreakOnePerLine) {
    const std::string text = format_text(in_function(
        "let record = Record { first_field: some_long_expression(alpha), second_field: "
        "another_long_expression(beta), third: 3 };"
    ));
    EXPECT_EQ(
        text,
        "fn f() {\n    let record = Record {\n        first_field: some_long_expression(alpha),\n"
        "        second_field: another_long_expression(beta),\n        third: 3,\n    };\n}\n"
    );
}

TEST(LongLines, ConditionsBreakBeforeOperatorsAndBraceMovesDown) {
    const std::string text = format_text(in_function(
        "if alpha > beta && beta > gamma_value_that_is_long && delta_value_also_long < "
        "epsilon_value_long_name { return alpha; }"
    ));
    EXPECT_EQ(
        text,
        "fn f() {\n    if alpha > beta\n        && beta > gamma_value_that_is_long\n"
        "        && delta_value_also_long < epsilon_value_long_name\n    {\n        return alpha;\n"
        "    }\n}\n"
    );
}

TEST(LongLines, BinaryChainsBreakBeforeOperators) {
    const std::string text = format_text(in_function(
        "let value = condition_holds(alpha) && other_condition_holds(beta) || "
        "fallback_condition_holds_too(gamma);"
    ));
    EXPECT_EQ(
        text,
        "fn f() {\n    let value = condition_holds(alpha) && other_condition_holds(beta)\n"
        "        || fallback_condition_holds_too(gamma);\n}\n"
    );
}

TEST(LongLines, MethodChainsBreakBeforeDots) {
    const std::string text = format_text(in_function(
        "result.first_call(argument_one).second_call(argument_two).third_call(argument_three)"
        ".fourth_call();"
    ));
    EXPECT_EQ(
        text,
        "fn f() {\n    result\n        .first_call(argument_one)\n        "
        ".second_call(argument_two)\n"
        "        .third_call(argument_three)\n        .fourth_call();\n}\n"
    );
}

TEST(LongLines, ShortChainsStayOnOneLine) {
    EXPECT_EQ(format_text(in_function("a.b().c().d();")), "fn f() { a.b().c().d(); }\n");
}

TEST(LongLines, ArraysBreakOnePerLine) {
    const std::string text = format_text(in_function(
        "let arr = [first_element_of_the_array, second_element_of_the_array, "
        "third_element_of_the_array, fourth_element];"
    ));
    EXPECT_EQ(
        text,
        "fn f() {\n    let arr = [\n        first_element_of_the_array,\n"
        "        second_element_of_the_array,\n        third_element_of_the_array,\n"
        "        fourth_element,\n    ];\n}\n"
    );
}

TEST(LongLines, EnumVariantsBreakWithTrailingCommas) {
    const std::string text = format_text(
        "enum Many { VariantNumberOne, VariantNumberTwo, VariantNumberThree, VariantNumberFour, "
        "VariantNumberFive }"
    );
    EXPECT_EQ(
        text,
        "enum Many {\n    VariantNumberOne,\n    VariantNumberTwo,\n    VariantNumberThree,\n"
        "    VariantNumberFour,\n    VariantNumberFive,\n}\n"
    );
}

TEST(LongLines, StructFieldsBreakOnePerLine) {
    const std::string text = format_text(
        "struct Wide { aaaaaaaaaaaaaaaaaaaa: i32; bbbbbbbbbbbbbbbbbbbbbbbb: i32; "
        "cccccccccccccccccccccc: i32; ddddddddddd: i32; }"
    );
    EXPECT_EQ(
        text,
        "struct Wide {\n    aaaaaaaaaaaaaaaaaaaa: i32;\n    bbbbbbbbbbbbbbbbbbbbbbbb: i32;\n"
        "    cccccccccccccccccccccc: i32;\n    ddddddddddd: i32;\n}\n"
    );
}

TEST(LongLines, LongBodiesInOneLineBlocksExpand) {
    const std::string text = format_text(
        "fn f() { return some_function_with_a_long_name(argument_one, argument_two, argument_3, "
        "argument_four); }"
    );
    EXPECT_LE(longest_line(text), 100U);
    EXPECT_NE(text.find("{\n"), std::string::npos);
}

TEST(LongLines, MatchArmBodiesMoveDownWhenTooLong) {
    const std::string text = format_text(in_function(
        "match alpha { VeryLongEnumName.VariantNumberOne(first_payload, second_payload) => "
        "compute_something_with(first_payload, second_payload, third_payload), _ => 0 }"
    ));
    EXPECT_LE(longest_line(text), 100U);
    EXPECT_NE(text.find("=>\n"), std::string::npos);
}

TEST(LongLines, MagicTrailingCommaKeepsListsBroken) {
    EXPECT_EQ(
        format_text(in_function("call(a, b,);")),
        "fn f() {\n    call(\n        a,\n        b,\n    );\n}\n"
    );
}

TEST(LongLines, ShortListsWithoutTrailingCommaCollapse) {
    EXPECT_EQ(format_text("fn f() { call(\n a,\n b\n); }"), "fn f() {\n    call(a, b);\n}\n");
}

TEST(LongLines, FormattedOutputStaysWithinTheLimit) {
    const std::string text = format_text(in_function(
        "let value = first_function(second_function(third_function(fourth_function("
        "argument_number_one, argument_number_two, argument_number_three, argument_four))));"
    ));
    EXPECT_LE(longest_line(text), 100U);
}

}
