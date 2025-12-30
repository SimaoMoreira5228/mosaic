#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <vector>

#include "format_fixture.hpp"

namespace mosaic::fmt {

namespace {

std::vector<std::string> comments_of(const std::string& text) {
    std::vector<std::string> result;
    std::size_t pos = 0;
    while (pos < text.size()) {
        if (text.compare(pos, 2, "//") == 0) {
            const std::size_t end = std::min(text.find('\n', pos), text.size());
            result.push_back(text.substr(pos, end - pos));
            pos = end;
        } else if (text.compare(pos, 2, "/*") == 0) {
            const std::size_t end = text.find("*/", pos) + 2;
            result.push_back(text.substr(pos, end - pos));
            pos = end;
        } else {
            ++pos;
        }
    }
    return result;
}

void expect_comments_preserved(const std::string& input) {
    const std::string output = format_text(input);
    ASSERT_EQ(output.rfind("ERROR", 0), std::string::npos) << output;
    EXPECT_EQ(comments_of(output), comments_of(input));
}

}

TEST(Comments, LeadingCommentsStayAboveTheirItem) {
    EXPECT_EQ(
        format_text("// about f\nfn f() {}\n\n\n// about g\n// more\nfn g() {}"),
        "// about f\nfn f() {}\n\n// about g\n// more\nfn g() {}\n"
    );
}

TEST(Comments, FileHeaderKeepsItsBlankLine) {
    EXPECT_EQ(format_text("// license\n\nmodule m;\n"), "// license\n\nmodule m;\n");
}

TEST(Comments, TrailingCommentsStayOnTheirLine) {
    EXPECT_EQ(
        format_text("fn f() {\n    let x = 1; // one\n    let y = 2;   // two\n}"),
        "fn f() {\n    let x = 1; // one\n    let y = 2; // two\n}\n"
    );
}

TEST(Comments, TrailingCommentAfterOpeningBrace) {
    EXPECT_EQ(
        format_text("struct S { // about S\n    x: i32;\n}"),
        "struct S { // about S\n    x: i32;\n}\n"
    );
}

TEST(Comments, CommentsBeforeClosingBraceStayInsideTheBlock) {
    EXPECT_EQ(
        format_text("fn f() {\n    a();\n    // last words\n}"),
        "fn f() {\n    a();\n    // last words\n}\n"
    );
}

TEST(Comments, CommentOnlyBlocksExpand) {
    EXPECT_EQ(
        format_text("fn f() {\n    // todo\n}\nfn g() { // todo\n}"),
        "fn f() {\n    // todo\n}\n\nfn g() {\n    // todo\n}\n"
    );
}

TEST(Comments, BlankLinesBetweenCommentsArePreserved) {
    EXPECT_EQ(
        format_text("fn f() {\n    a();\n\n    // one\n\n    // two\n    b();\n}"),
        "fn f() {\n    a();\n\n    // one\n\n    // two\n    b();\n}\n"
    );
}

TEST(Comments, BlankLinesBetweenCommentsAreCapped) {
    EXPECT_EQ(
        format_text("fn f() {\n    // one\n\n\n\n    // two\n    a();\n}"),
        "fn f() {\n    // one\n\n    // two\n    a();\n}\n"
    );
}

TEST(Comments, CommentsInsideArgumentLists) {
    EXPECT_EQ(
        format_text("fn f() { call(a, // first\n b, // second\n); }"),
        "fn f() {\n    call(\n        a, // first\n        b, // second\n    );\n}\n"
    );
}

TEST(Comments, OwnLineCommentsInsideLists) {
    EXPECT_EQ(
        format_text("fn f() { call(\n // about a\n a,\n b\n // after b\n); }"),
        "fn f() {\n    call(\n        // about a\n        a,\n        b,\n        // after b\n    "
        ");\n}\n"
    );
}

TEST(Comments, InlineBlockCommentsStayInline) {
    EXPECT_EQ(
        format_text("fn f(a: i32 /* first */, /* second */ b: i32) {}"),
        "fn f(a: i32 /* first */, /* second */ b: i32) {}\n"
    );
}

TEST(Comments, MultiLineBlockCommentsAreKeptVerbatim) {
    const std::string input = "/* one\n   two\n     three */\nfn f() {}\n";
    EXPECT_EQ(format_text(input), input);
}

TEST(Comments, CommentsAtTheEndOfTheFile) {
    EXPECT_EQ(
        format_text("fn f() {}\n// the end\n/* really */"),
        "fn f() {}\n// the end\n/* really */\n"
    );
}

TEST(Comments, FileWithOnlyComments) {
    EXPECT_EQ(format_text("// nothing\n\n// here"), "// nothing\n\n// here\n");
}

TEST(Comments, MatchArmComments) {
    EXPECT_EQ(
        format_text("fn f() { match x {\n // zero\n 0 => 1, // one\n _ => 2\n // end\n } }"),
        "fn f() {\n    match x {\n        // zero\n        0 => 1, // one\n        _ => 2,\n"
        "        // end\n    }\n}\n"
    );
}

TEST(Comments, CommentsBetweenStructMembers) {
    EXPECT_EQ(
        format_text("struct S {\n    // a\n    a: i32; // a1\n\n    // b\n    b: i32;\n}"),
        "struct S {\n    // a\n    a: i32; // a1\n\n    // b\n    b: i32;\n}\n"
    );
}

TEST(Comments, CommentsBeforeAttributes) {
    EXPECT_EQ(format_text("// doc\n@inline\nfn f() {}"), "// doc\n@inline\nfn f() {}\n");
}

TEST(Comments, CommentAfterElseBrace) {
    expect_comments_preserved("fn f() { if a { b(); } // done\n else { c(); } }");
}

TEST(Comments, EveryCommentSurvivesAwkwardPlacements) {
    expect_comments_preserved(
        "fn f(/* a */ x /* b */ : /* c */ i32 /* d */) /* e */ -> /* f */ i32 {}"
    );
    expect_comments_preserved("fn f() { let /* a */ x /* b */ = /* c */ 1 /* d */ ; /* e */ }");
    expect_comments_preserved("fn f() { a // one\n + // two\n b // three\n ; }");
    expect_comments_preserved("fn f() { x.a() // one\n .b() // two\n .c() // three\n ; }");
    expect_comments_preserved(
        "struct /* a */ S /* b */ { /* c */ x: i32 /* d */ ; /* e */ } /* f */"
    );
    expect_comments_preserved("enum E { A /* a */, /* b */ B(i32 /* c */), /* d */ }");
    expect_comments_preserved("fn f() { match x { /* a */ A /* b */ => /* c */ 1 /* d */ , } }");
}

TEST(Comments, StrayCommentTextInsideStringsIsNotAComment) {
    EXPECT_EQ(
        format_text("fn f() { let s = \"// not a comment\"; }"),
        "fn f() { let s = \"// not a comment\"; }\n"
    );
}

TEST(Comments, NestedBlockCommentsAreOneComment) {
    const std::string input = "/* outer /* inner */ still */\nfn f() {}\n";
    EXPECT_EQ(format_text(input), input);
}

}
