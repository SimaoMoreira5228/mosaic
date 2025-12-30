#include <gtest/gtest.h>

#include <chrono>
#include <string>

#include "format_fixture.hpp"

namespace mosaic::fmt {

namespace {

std::string repeat(const std::string& unit, std::size_t count) {
    std::string result;
    result.reserve(unit.size() * count);
    for (std::size_t i = 0; i < count; ++i) {
        result += unit;
    }
    return result;
}

std::string one_megabyte_program() {
    std::string program = "module big;\n";
    std::size_t index = 0;

    while (program.size() < 1U << 20) {
        const std::string n = std::to_string(index++);
        program += "// helper number " + n + "\n";
        program += "pub fn compute" + n + "(alpha: i32, beta: i32) -> i32 {\n";
        program += "let total = alpha+beta*2;  // sum\n";
        program += "if alpha>beta && beta>gamma_value_that_is_long && "
                   "delta_value_long<epsilon_value_long_name {\n";
        program +=
            "return call_some_function(alpha, beta, gamma_value_that_is_long, delta_value_long);\n";
        program += "}\n";
        program +=
            "let v = "
            "xs.iter().map(is_thing).filter(is_valid).collect().into_iter().rev().take(10);\n";
        program += "match total { 0 | 1 => alpha, k if k > 100 => beta, _ => { total } }\n";
        program += "}\n\n";
        program +=
            "struct S" + n + " { a: i32; b: Vec<Vec<i32>>; fn get(&self) -> i32 { return a; } }\n";
    }
    return program;
}

bool optimized_without_sanitizers() {
#if defined(NDEBUG) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
    return true;
#else
    return false;
#endif
}

double seconds_to_format(const std::string& program) {
    const auto start = std::chrono::steady_clock::now();
    const auto formatted = try_format(program);
    const std::chrono::duration<double> elapsed = std::chrono::steady_clock::now() - start;

    EXPECT_TRUE(formatted.has_value());
    return elapsed.count();
}

}

TEST(Stress, OneMegabyteFormatsQuicklyAndStaysStable) {
    const std::string program = one_megabyte_program();
    ASSERT_GE(program.size(), 1U << 20);

    const double seconds = seconds_to_format(program);
    if (optimized_without_sanitizers()) {
        EXPECT_LT(seconds, 1.0);
    }

    const auto formatted = try_format(program);
    ASSERT_TRUE(formatted.has_value());

    const auto again = try_format(*formatted);
    ASSERT_TRUE(again.has_value());
    EXPECT_EQ(*formatted, *again);
}

TEST(Stress, FormattingTimeGrowsLinearly) {
    const std::string program = one_megabyte_program();
    const std::string quarter =
        program.substr(0, program.find("// helper number", program.size() / 4));

    const double small = seconds_to_format(quarter);
    const double large = seconds_to_format(program);
    EXPECT_LT(large, small * 12.0 + 0.05);
}

TEST(Stress, LongBinaryChainDoesNotOverflowTheStack) {
    std::string program = "fn f() { let x = a0";
    for (int i = 1; i < 50000; ++i) {
        program += " + a" + std::to_string(i % 10);
    }
    program += "; }";

    const auto formatted = try_format(program);
    ASSERT_TRUE(formatted.has_value());
    EXPECT_NE(formatted->find("\n        + a9"), std::string::npos);
}

TEST(Stress, LongMethodChainDoesNotOverflowTheStack) {
    std::string program = "fn f() { let x = a";
    for (int i = 0; i < 50000; ++i) {
        program += ".m" + std::to_string(i % 10) + "()";
    }
    program += "; }";

    const auto formatted = try_format(program);
    ASSERT_TRUE(formatted.has_value());
    EXPECT_NE(formatted->find("\n        .m9()"), std::string::npos);
}

TEST(Stress, LongFieldAndIndexChainsDoNotOverflowTheStack) {
    const std::string fields = "fn f() { let x = a" + repeat(".f", 50000) + "; }";
    const std::string indexes = "fn f() { let x = a" + repeat("[1]", 50000) + "; }";
    const std::string arrays = "fn f() { let x: T" + repeat("[1]", 50000) + " = 0; }";
    const std::string casts = "fn f() { let x = a" + repeat(" as u8", 50000) + "; }";

    EXPECT_TRUE(try_format(fields).has_value());
    EXPECT_TRUE(try_format(indexes).has_value());
    EXPECT_TRUE(try_format(arrays).has_value());
    EXPECT_TRUE(try_format(casts).has_value());
}

TEST(Stress, DeepNestingWithinTheParserLimitFormats) {
    std::string program = "fn f() { let x = ";
    program += repeat("(", 20) + "a" + repeat(")", 20);
    program += "; }";

    const auto formatted = try_format(program);
    ASSERT_TRUE(formatted.has_value());
    EXPECT_NE(formatted->find("((((("), std::string::npos);
}

TEST(Stress, NestingNearTheParserLimitFormats) {
    const std::string blocks = "fn f() " + repeat("{ ", 250) + "x();" + repeat(" }", 250);
    const std::string calls =
        "fn f() { let x = " + repeat("g(", 120) + "a" + repeat(")", 120) + "; }";
    const std::string ifs =
        "fn f() { " + repeat("if a { ", 120) + "x();" + repeat(" }", 120) + " }";

    for (const std::string* program : {&blocks, &calls, &ifs}) {
        const auto formatted = try_format(*program);
        ASSERT_TRUE(formatted.has_value());

        const auto again = try_format(*formatted);
        ASSERT_TRUE(again.has_value());
        EXPECT_EQ(*formatted, *again);
    }
}

TEST(Stress, ManyCommentsInOneGap) {
    std::string program = "fn f() {\n";
    program += repeat("    // note\n", 50000);
    program += "    a();\n}\n";

    const auto formatted = try_format(program);
    ASSERT_TRUE(formatted.has_value());
    EXPECT_EQ(*formatted, program);
}

}
