#include <gtest/gtest.h>

#include <cstddef>
#include <string>
#include <string_view>

#include "parse_fixture.hpp"

namespace mosaic::front {

namespace {

constexpr std::size_t chain_terms = 100000;

std::string repeat(std::string_view piece, std::size_t count) {
    std::string out;
    out.reserve(piece.size() * count);
    for (std::size_t i = 0; i < count; ++i) {
        out += piece;
    }
    return out;
}

std::string chain_source(std::string_view head, std::string_view link) {
    std::string source = "fn t() { ";
    source += head;
    source += repeat(link, chain_terms);
    source += " }";
    return source;
}

std::string chain_dump(const std::string& source) {
    const Parsed parsed = parse_source(source);
    EXPECT_TRUE(parsed.ok());
    return dump_expr(parsed.ast, parsed.interner, parsed.first_body().tail);
}

}

TEST(DumpDepth, LongLeftNestedBinaryChain) {
    const std::string dumped = chain_dump(chain_source("a", " + a"));

    EXPECT_EQ(dumped, repeat("(+ ", chain_terms) + "a" + repeat(" a)", chain_terms));
}

TEST(DumpDepth, LongMethodCallChain) {
    const std::string dumped = chain_dump(chain_source("a", ".f(1)"));

    EXPECT_EQ(dumped, repeat("(mcall ", chain_terms) + "a" + repeat(" f 1)", chain_terms));
}

TEST(DumpDepth, LongFieldAndIndexChain) {
    const std::string fields = chain_dump(chain_source("a", ".b"));
    EXPECT_EQ(fields, repeat("(. ", chain_terms) + "a" + repeat(" b)", chain_terms));

    const std::string indexes = chain_dump(chain_source("a", "[0]"));
    EXPECT_EQ(indexes, repeat("(index ", chain_terms) + "a" + repeat(" 0)", chain_terms));
}

TEST(DumpDepth, MixedSpineKeepsOperandOrder) {
    EXPECT_EQ(
        expr_dump("a.b(1)[2] as i32 + c(3)"),
        "(+ (as (index (mcall a b 1) 2) i32) (call c 3))"
    );
}

TEST(DumpDepth, SpineInsideSpineOperands) {
    EXPECT_EQ(expr_dump("f(g(a + b) + c).h"), "(. (call f (+ (call g (+ a b)) c)) h)");
}

}
