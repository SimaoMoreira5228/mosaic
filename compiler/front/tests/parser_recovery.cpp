#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "parse_fixture.hpp"

namespace mosaic::front {

namespace {

using Codes = std::vector<std::string>;

bool contains(const std::string& haystack, const std::string& needle) {
    return haystack.find(needle) != std::string::npos;
}

std::string
nested(const std::string& open, const std::string& inner, const std::string& close, int n) {
    std::string result;
    for (int i = 0; i < n; ++i) {
        result += open;
    }
    result += inner;
    for (int i = 0; i < n; ++i) {
        result += close;
    }
    return result;
}

}

TEST(ParserRecovery, MissingExpressionDoesNotSwallowFollowingStatements) {
    const Parsed parsed = parse_source("fn a() { let x = ; let y = 2; }\nfn b() { return 1; }");

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-EXPR"});
    EXPECT_TRUE(contains(parsed.dump_all(), "(let y - 2)"));
    EXPECT_TRUE(contains(parsed.dump_all(), "(fn b () (block (return 1)))"));
}

TEST(ParserRecovery, MissingSemicolonBeforeStatementKeywordKeepsBothStatements) {
    const Parsed parsed = parse_source("fn a() { let x = 1 let y = 2; }");

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-EXPECTED"});
    EXPECT_EQ(parsed.dump_all(), "(fn a () (block (let x - 1) (let y - 2)))\n");
}

TEST(ParserRecovery, TwoIndependentErrorsAreBothReported) {
    const Parsed parsed = parse_source("fn a() { let x = ; let y = 2; foo(; z; }\nfn b() {}");

    EXPECT_EQ(parsed.codes(), (Codes{"E-PARSE-EXPR", "E-PARSE-EXPR"}));
    EXPECT_TRUE(contains(parsed.dump_all(), "(fn b () (block))"));
}

TEST(ParserRecovery, UnclosedBlockStopsAtNextItemKeyword) {
    const Parsed parsed = parse_source("fn a() { if x { }\nfn ok() {}");

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-EXPECTED"});
    EXPECT_TRUE(contains(parsed.dump_all(), "(fn ok () (block))"));
}

TEST(ParserRecovery, UnclosedLoopBeforeStructKeepsStruct) {
    const Parsed parsed = parse_source("fn a() { loop {\nstruct S { x: i32; }");

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-EXPECTED"});
    EXPECT_TRUE(contains(parsed.dump_all(), "(field x:i32)"));
}

TEST(ParserRecovery, BadFieldTypeKeepsOtherFields) {
    const Parsed parsed = parse_source("struct S { x: ; y: i32; }\nfn ok() {}");

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-TYPE"});
    EXPECT_TRUE(contains(parsed.dump_all(), "(field y:i32)"));
    EXPECT_TRUE(contains(parsed.dump_all(), "(fn ok () (block))"));
}

TEST(ParserRecovery, StatementAtTopLevelIsAnItemError) {
    const Parsed parsed = parse_source("let x = 1;\nfn ok() {}");

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-ITEM"});
    EXPECT_TRUE(contains(parsed.dump_all(), "(error-item)"));
    EXPECT_TRUE(contains(parsed.dump_all(), "(fn ok () (block))"));
}

TEST(ParserRecovery, StrayClosingBraceAtTopLevel) {
    const Parsed parsed = parse_source("fn a() { 1 }\n}\nfn b() {}");

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-ITEM"});
    EXPECT_TRUE(contains(parsed.dump_all(), "(fn b () (block))"));
}

TEST(ParserRecovery, UnbalancedParameterListStillParsesNextItem) {
    const Parsed parsed = parse_source("fn a( { }\nfn ok() {}");

    EXPECT_FALSE(parsed.ok());
    EXPECT_TRUE(contains(parsed.dump_all(), "(fn ok () (block))"));
}

TEST(ParserRecovery, BrokenEnumVariantListKeepsFollowingItem) {
    const Parsed parsed = parse_source("enum E { A(, B }\nfn ok() {}");

    EXPECT_FALSE(parsed.ok());
    EXPECT_TRUE(contains(parsed.dump_all(), "(fn ok () (block))"));
}

TEST(ParserRecovery, MissingCommaBetweenMatchArms) {
    const Parsed parsed = parse_source("fn a() { match x { 1 => 2 3 => 4 } }\nfn ok() {}");

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-EXPECTED"});
    EXPECT_TRUE(contains(parsed.dump_all(), "(fn ok () (block))"));
}

TEST(ParserRecovery, MissingGenericClose) {
    const Parsed parsed = parse_source("fn a() { let x: Vec<i32 = 1; }\nfn ok() {}");

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-EXPECTED"});
    EXPECT_TRUE(contains(parsed.dump_all(), "(fn ok () (block))"));
}

TEST(ParserRecovery, StructLiteralInMatchHeadIsRejected) {
    const Parsed parsed = parse_source("fn a() { match Foo { x: 1 } { _ => 1 } }");

    EXPECT_FALSE(parsed.ok());
}

TEST(ParserRecovery, LetWithoutInitializerIsReported) {
    const Parsed parsed = parse_source("fn a() { let x; }");

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-LET-INIT"});
}

TEST(ParserRecovery, VarWithoutInitializerIsAccepted) {
    const Parsed parsed = parse_source("fn a() { var x: i32; }");

    EXPECT_TRUE(parsed.ok());
}

TEST(ParserRecovery, ReceiverMustBeFirstParameter) {
    const Parsed parsed = parse_source("struct S { fn f(x: i32, &self) {} }");

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-RECEIVER"});
}

TEST(ParserRecovery, TruncatedInputTerminatesWithOneError) {
    for (const char* source :
         {"fn",
          "pub",
          "@",
          "struct S {",
          "fn f(",
          "fn f() {",
          "enum E {",
          "import",
          "module",
          "fn f() { match x {",
          "fn f() { f(1,"}) {
        const Parsed parsed = parse_source(source);
        EXPECT_FALSE(parsed.ok()) << source;
    }
}

TEST(ParserRecovery, LexerErrorsDoNotCascadeIntoParserErrors) {
    const Parsed parsed = parse_source("fn a() { let x = $; }");

    EXPECT_EQ(parsed.codes(), Codes{"E-LEX-UNEXPECTED-CHARACTER"});
}

TEST(ParserRecovery, ErrorNodesKeepTheTreeWellFormed) {
    const Parsed parsed = parse_source("fn a() { x = ; }");

    EXPECT_EQ(parsed.dump_all(), "(fn a () (block (= x (error))))\n");
}

TEST(ParserRecovery, GarbageInputAlwaysTerminates) {
    for (const char* source :
         {")))))",
          "}}}}}",
          "]]]",
          ";;;;",
          "fn fn fn fn",
          "struct struct",
          "{{{{",
          "@@@@",
          ">>>>>>",
          "&&&&&&",
          "'a: 'b: 'c:",
          "=> => =>",
          "match match match",
          "fn f<<<<>>>>() {}",
          "enum { , , , }"}) {
        const Parsed parsed = parse_source(source);
        EXPECT_FALSE(parsed.ok()) << source;
    }
}

TEST(ParserDepth, NestedParenthesesWithinLimitParse) {
    const Parsed parsed = parse_source("fn t() { let x = " + nested("(", "1", ")", 50) + "; }");

    EXPECT_TRUE(parsed.ok());
}

TEST(ParserDepth, DeepParenthesesReportOneDepthError) {
    const Parsed parsed = parse_source("fn t() { let x = " + nested("(", "1", ")", 5000) + "; }");

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-DEPTH"});
}

TEST(ParserDepth, DeepUnaryChainReportsDepthError) {
    const Parsed parsed = parse_source("fn t() { let x = " + std::string(20000, '-') + "1; }");

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-DEPTH"});
}

TEST(ParserDepth, DeepBlocksReportDepthError) {
    const Parsed parsed = parse_source("fn t() " + nested("{", "", "}", 5000));

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-DEPTH"});
}

TEST(ParserDepth, DeepReferenceTypesReportDepthError) {
    const Parsed parsed = parse_source("fn t() { let x: " + std::string(20000, '&') + "T = 0; }");

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-DEPTH"});
}

TEST(ParserDepth, DeepGenericTypesReportDepthError) {
    const Parsed parsed =
        parse_source("fn t() { let x: " + nested("Vec<", "T", ">", 5000) + " = 0; }");

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-DEPTH"});
}

TEST(ParserDepth, DeepPatternsReportDepthError) {
    const Parsed parsed =
        parse_source("fn t() { let " + nested("Some(", "x", ")", 5000) + " = 0; }");

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-DEPTH"});
}

TEST(ParserDepth, DeepArraysReportDepthError) {
    const Parsed parsed = parse_source("fn t() { let x = " + nested("[", "1", "]", 5000) + "; }");

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-DEPTH"});
}

TEST(ParserDepth, DeepElseIfChainReportsDepthError) {
    std::string source = "fn t() { if a { }";
    for (int i = 0; i < 5000; ++i) {
        source += " else if a { }";
    }
    source += " }";

    const Parsed parsed = parse_source(source);

    EXPECT_EQ(parsed.codes(), Codes{"E-PARSE-DEPTH"});
}

TEST(ParserDepth, LongFlatExpressionDoesNotRecurse) {
    std::string source = "fn t() { let x = 1";
    for (int i = 0; i < 50000; ++i) {
        source += " + 1";
    }
    source += "; }";

    const Parsed parsed = parse_source(source);

    EXPECT_TRUE(parsed.ok());
}

TEST(ParserDepth, LongArgumentListDoesNotRecurse) {
    std::string source = "fn t() { f(1";
    for (int i = 0; i < 50000; ++i) {
        source += ", 1";
    }
    source += "); }";

    const Parsed parsed = parse_source(source);

    EXPECT_TRUE(parsed.ok());
}

TEST(ParserDepth, ManyItemsDoNotRecurse) {
    std::string source;
    for (int i = 0; i < 20000; ++i) {
        source += "fn f() {}\n";
    }

    const Parsed parsed = parse_source(source);

    EXPECT_TRUE(parsed.ok());
    EXPECT_EQ(parsed.ast.module.items.count, 20000U);
}

TEST(ParserRecovery, IndentedFunctionInsideBlockIsNested) {
    const Parsed parsed = parse_source("fn a() {\n    fn inner() {}\n}\nfn b() {}");

    EXPECT_TRUE(parsed.ok());
    EXPECT_TRUE(contains(parsed.dump_all(), "(fn inner () (block))"));
    EXPECT_TRUE(contains(parsed.dump_all(), "(fn b () (block))"));
}
}
