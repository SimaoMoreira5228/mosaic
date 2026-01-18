#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "parse_fixture.hpp"

namespace mosaic::front {

TEST(ParserStmts, LetAndVarBindings) {
    EXPECT_EQ(block_dump("let count: i32 = 5;"), "(block (let count i32 5))");
    EXPECT_EQ(block_dump("var total: i32 = 0;"), "(block (var total i32 0))");
    EXPECT_EQ(block_dump("var inferred = 12;"), "(block (var inferred - 12))");
    EXPECT_EQ(block_dump("var later: i32;"), "(block (var later i32 -))");
}

TEST(ParserStmts, LetPatterns) {
    EXPECT_EQ(block_dump("let _ = f();"), "(block (let _ - (call f)))");
    EXPECT_EQ(block_dump("let Some(v) = f();"), "(block (let (Some v) - (call f)))");
    EXPECT_EQ(block_dump("let Point { x, y } = p;"), "(block (let (struct Point x y) - p))");
}

TEST(ParserStmts, ReferenceBindingPatterns) {
    EXPECT_EQ(block_dump("let Some(&v) = o;"), "(block (let (Some (ref v)) - o))");
    EXPECT_EQ(block_dump("let Some(&mut v) = o;"), "(block (let (Some (ref mut v)) - o))");
    EXPECT_EQ(
        block_dump("let Point { x: &v, .. } = p;"),
        "(block (let (struct Point (x (ref v)) ..) - p))"
    );
}

TEST(ParserStmts, DeferForms) {
    EXPECT_EQ(block_dump("defer f.close();"), "(block (defer (mcall f close)))");
    EXPECT_EQ(block_dump("defer { a(); b(); }"), "(block (defer (block (call a) (call b))))");
    EXPECT_EQ(block_dump("errdefer free(p);"), "(block (errdefer (call free p)))");
    EXPECT_EQ(block_dump("errdefer { undo(); };"), "(block (errdefer (block (call undo))))");
}

TEST(ParserStmts, ExpressionStatementsAndTail) {
    EXPECT_EQ(block_dump("a(); b();"), "(block (call a) (call b))");
    EXPECT_EQ(block_dump("a(); b()"), "(block (call a) (call b))");
    EXPECT_EQ(block_dump(";;"), "(block)");
    EXPECT_EQ(block_dump("x *= factor; y *= factor;"), "(block (*= x factor) (*= y factor))");
}

TEST(ParserStmts, IfElseChain) {
    EXPECT_EQ(
        block_dump("if a { b(); } else if c { d(); } else { e(); }"),
        "(block (if a (block (call b)) (if c (block (call d)) (block (call e)))))"
    );
}

TEST(ParserStmts, IfLet) {
    EXPECT_EQ(
        block_dump("if let Some(v) = f() { v } else { 0 }"),
        "(block (iflet (Some v) (call f) (block v) (block 0)))"
    );
}

TEST(ParserStmts, WhileAndWhileLet) {
    EXPECT_EQ(block_dump("while i < n { i += 1; }"), "(block (while (< i n) (block (+= i 1))))");
    EXPECT_EQ(
        block_dump("while let Some(v) = it.next() { use(v); }"),
        "(block (whilelet (Some v) (mcall it next) (block (call use v))))"
    );
}

TEST(ParserStmts, LoopAndForIn) {
    EXPECT_EQ(block_dump("loop { break 5; }"), "(block (loop (block (break 5))))");
    EXPECT_EQ(
        block_dump("for i in 0..n { continue; }"),
        "(block (for i (range 0 n) (block (continue))))"
    );
    EXPECT_EQ(
        block_dump("for Pair { a, b } in pairs { a; }"),
        "(block (for (struct Pair a b) pairs (block a)))"
    );
}

TEST(ParserStmts, LabeledLoopsAndJumps) {
    EXPECT_EQ(
        block_dump("'outer: loop { break 'outer; }"),
        "(block (loop 'outer (block (break 'outer))))"
    );
    EXPECT_EQ(
        block_dump("'rows: for r in rs { 'cols: while c { continue 'rows; } }"),
        "(block (for 'rows r rs (block (while 'cols c (block (continue 'rows))))))"
    );
    EXPECT_EQ(block_dump("loop { break 'a 1; }"), "(block (loop (block (break 'a 1))))");
}

TEST(ParserStmts, ReturnWithAndWithoutValue) {
    EXPECT_EQ(block_dump("return;"), "(block (return))");
    EXPECT_EQ(block_dump("return Ok();"), "(block (return (call Ok)))");
    EXPECT_EQ(block_dump("if x { return }"), "(block (if x (block (return))))");
}

TEST(ParserStmts, MatchArms) {
    EXPECT_EQ(
        block_dump("match s { Shape.Circle(r) => 3 * r, Shape.Rect { w, h } => w * h, }"),
        "(block (match s (arm (Shape.Circle r) (* 3 r)) (arm (struct Shape.Rect w h) (* w "
        "h))))"
    );
}

TEST(ParserStmts, MatchPatternKinds) {
    EXPECT_EQ(
        block_dump("match x { 1 => a, -2 => b, \"s\" => c, true => d, null => e, _ => f }"),
        "(block (match x (arm 1 a) (arm -2 b) (arm \"s\" c) (arm true d) (arm null e) (arm _ "
        "f)))"
    );
    EXPECT_EQ(
        block_dump("match x { A.B => 1, v => 2, A | B => 3 }"),
        "(block (match x (arm A.B 1) (arm v 2) (arm (or A B) 3)))"
    );
}

TEST(ParserStmts, MatchArmsWithGuardsAndBlockBodies) {
    EXPECT_EQ(
        block_dump("match x { n if n > 1 => { a(); } _ => b() }"),
        "(block (match x (arm n when (> n 1) (block (call a))) (arm _ (call b))))"
    );
}

TEST(ParserStmts, MatchArmsMayJumpOut) {
    EXPECT_EQ(
        block_dump("match x { A => return 1, B => break, _ => continue }"),
        "(block (match x (arm A (return 1)) (arm B (break)) (arm _ (continue))))"
    );
}

TEST(ParserStmts, MatchIsAValueWhenAssigned) {
    EXPECT_EQ(
        block_dump("return match s { A => 1, B => 2 };"),
        "(block (return (match s (arm A 1) (arm B 2))))"
    );
}

TEST(ParserStmts, UnsafeBlockStatement) {
    EXPECT_EQ(
        block_dump("unsafe { let _ = close(h); }"),
        "(block (unsafe (let _ - (call close h))))"
    );
}

TEST(ParserStmts, NestedBlocks) {
    EXPECT_EQ(block_dump("{ { a(); } }"), "(block (block (block (call a))))");
}

TEST(ParserStmts, BlockLikeStatementEndsWithoutSemicolon) {
    EXPECT_EQ(
        block_dump("if a { b(); } *p = 1;"),
        "(block (if a (block (call b))) (= (deref p) 1))"
    );
    EXPECT_EQ(block_dump("match a { _ => 1 } -x;"), "(block (match a (arm _ 1)) (neg x))");
}

TEST(ParserStmts, BlockTailIsTheLastExpressionWithoutSemicolon) {
    const Parsed parsed = parse_source("fn t() -> i32 { let x = 1; x + 1 }");

    ASSERT_TRUE(parsed.ok());
    const BlockExpr& body = parsed.first_body();
    EXPECT_EQ(parsed.ast.stmt_lists[body.statements].size(), 1U);
    EXPECT_TRUE(body.tail.valid());
}

TEST(ParserStmts, BlockWithoutTailHasNoTail) {
    const Parsed parsed = parse_source("fn t() { x(); }");

    ASSERT_TRUE(parsed.ok());
    EXPECT_FALSE(parsed.first_body().tail.valid());
}

TEST(ParserStmts, TrailingAttributeOnBinding) {
    EXPECT_EQ(block_dump("var x = open() @manual;"), "(block (var x - (call open) @manual))");
    EXPECT_EQ(block_dump("var x: i32 @manual;"), "(block (var x i32 - @manual))");
    EXPECT_EQ(block_dump("let x = f() @a @b(1);"), "(block (let x - (call f) @a @b(1)))");
}

TEST(ParserStmts, AttributeIsStoredOnTheBinding) {
    const Parsed parsed = parse_source("fn t() { var x = 1 @manual; }");
    ASSERT_TRUE(parsed.ok());

    const StmtId id = parsed.ast.stmt_lists[parsed.first_body().statements][0];
    const auto& let = std::get<LetStmt>(parsed.ast.stmts[id].data);

    ASSERT_EQ(let.attrs.count, 1U);
    EXPECT_EQ(parsed.interner.resolve(parsed.ast.attrs[let.attrs][0].name), "manual");
}

TEST(ParserStmts, NestedFunctionsAndConstants) {
    EXPECT_EQ(
        block_dump("const N: usize = 4; fn inner(x: i32) -> i32 { return x; } inner(N);"),
        "(block (const N usize 4) (fn inner (x:i32) -> i32 (block (return x))) (call inner N))"
    );
}

TEST(ParserStmts, NestedStructsEnumsAndAliases) {
    const std::string dump =
        block_dump("struct P { x: i32; } enum E { A, B } type Id = u32; let p = P { x: 1 };");

    EXPECT_NE(dump.find("(struct P"), std::string::npos);
    EXPECT_NE(dump.find("(enum E"), std::string::npos);
    EXPECT_NE(dump.find("(type Id u32)"), std::string::npos);
    EXPECT_NE(dump.find("(let p"), std::string::npos);
}

TEST(ParserStmts, NestedItemsAcceptAttributesAndQualifiers) {
    const Parsed parsed = parse_source(
        "fn t() {\n  @inline fn a() {}\n  static fn b() {}\n  unsafe fn c() {}\n  unsafe { d(); "
        "}\n}"
    );

    ASSERT_TRUE(parsed.ok());
    EXPECT_EQ(parsed.first_body().statements.count, 3U);
    EXPECT_TRUE(parsed.first_body().tail.valid());
}

TEST(ParserStmts, NestedItemIsAStatement) {
    const Parsed parsed = parse_source("fn t() {\n  fn inner() {}\n}");
    ASSERT_TRUE(parsed.ok());

    const StmtId id = parsed.ast.stmt_lists[parsed.first_body().statements][0];
    const auto& stmt = std::get<ItemStmt>(parsed.ast.stmts[id].data);

    EXPECT_TRUE(std::holds_alternative<FnItem>(parsed.ast.items[stmt.item].data));
}
}
