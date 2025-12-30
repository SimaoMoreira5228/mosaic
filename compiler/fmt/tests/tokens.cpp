#include <gtest/gtest.h>

#include <string>

#include "verify/tokens.hpp"

namespace mosaic::fmt {

TEST(TokenStream, WhitespaceAndCommentsAreIgnored) {
    EXPECT_TRUE(same_token_stream("fn  f( ){ }", "fn f() {}"));
    EXPECT_TRUE(same_token_stream("fn f() {} // c", "/* c */ fn f() {}"));
}

TEST(TokenStream, DifferentTokensAreDetected) {
    EXPECT_FALSE(same_token_stream("fn f() {}", "fn g() {}"));
    EXPECT_FALSE(same_token_stream("a + b", "a - b"));
    EXPECT_FALSE(same_token_stream("a b", "a b c"));
    EXPECT_FALSE(same_token_stream("\"x\"", "\"y\""));
}

TEST(TokenStream, TrailingCommasAreIgnored) {
    EXPECT_TRUE(same_token_stream("f(a, b)", "f(a, b,)"));
    EXPECT_TRUE(same_token_stream("[1, 2,]", "[1, 2]"));
    EXPECT_FALSE(same_token_stream("f(a, b)", "f(a b)"));
}

TEST(TokenStream, StraySemicolonsAreIgnored) {
    EXPECT_TRUE(same_token_stream("{ a; ; b; }", "{ a; b; }"));
    EXPECT_FALSE(same_token_stream("{ a; b; }", "{ a b; }"));
}

TEST(TokenStream, AdjacentClosingAnglesAreEquivalent) {
    EXPECT_TRUE(same_token_stream("Vec<Vec<T> >", "Vec<Vec<T>>"));
    EXPECT_TRUE(same_token_stream("& &x", "&&x"));
}

}
