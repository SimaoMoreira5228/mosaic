#include <gtest/gtest.h>

#include <string>

#include "parse_fixture.hpp"

namespace mosaic::front {

TEST(ParserExprs, MultiplicationBindsTighterThanAddition) {
    EXPECT_EQ(expr_dump("1 + 2 * 3"), "(+ 1 (* 2 3))");
    EXPECT_EQ(expr_dump("1 * 2 + 3"), "(+ (* 1 2) 3)");
    EXPECT_EQ(expr_dump("(1 + 2) * 3"), "(* (+ 1 2) 3)");
}

TEST(ParserExprs, BinaryOperatorsAreLeftAssociative) {
    EXPECT_EQ(expr_dump("a - b - c"), "(- (- a b) c)");
    EXPECT_EQ(expr_dump("a / b % c"), "(% (/ a b) c)");
}

TEST(ParserExprs, AssignmentIsRightAssociativeAndLowest) {
    EXPECT_EQ(expr_dump("a = b = c"), "(= a (= b c))");
    EXPECT_EQ(expr_dump("a += b + 1"), "(+= a (+ b 1))");
    EXPECT_EQ(expr_dump("x <<= 2"), "(<<= x 2)");
    EXPECT_EQ(expr_dump("x >>= 2"), "(>>= x 2)");
}

TEST(ParserExprs, LogicalAndComparisonPrecedence) {
    EXPECT_EQ(expr_dump("a || b && c == d"), "(|| a (&& b (== c d)))");
    EXPECT_EQ(expr_dump("a < b == c >= d"), "(>= (== (< a b) c) d)");
}

TEST(ParserExprs, BitwiseOperatorsBindTighterThanComparison) {
    EXPECT_EQ(expr_dump("a & b | c ^ d << 1"), "(| (& a b) (^ c (<< d 1)))");
    EXPECT_EQ(expr_dump("a & 1 == 0"), "(== (& a 1) 0)");
    EXPECT_EQ(expr_dump("a >> 2 + 1"), "(>> a (+ 2 1))");
}

TEST(ParserExprs, UnaryOperatorsBindTighterThanBinary) {
    EXPECT_EQ(expr_dump("-a + b"), "(+ (neg a) b)");
    EXPECT_EQ(expr_dump("!a && ~b"), "(&& (not a) (bitnot b))");
    EXPECT_EQ(expr_dump("*p = 1"), "(= (deref p) 1)");
    EXPECT_EQ(expr_dump("- - a"), "(neg (neg a))");
}

TEST(ParserExprs, BorrowForms) {
    EXPECT_EQ(expr_dump("&x"), "(ref x)");
    EXPECT_EQ(expr_dump("&mut x"), "(refmut x)");
    EXPECT_EQ(expr_dump("&raw mut h"), "(refrawmut h)");
    EXPECT_EQ(expr_dump("&x.y"), "(ref (. x y))");
}

TEST(ParserExprs, DoubleAmpersandSplitsIntoTwoBorrows) {
    EXPECT_EQ(expr_dump("&&x"), "(ref (ref x))");
    EXPECT_EQ(expr_dump("&&mut x"), "(ref (refmut x))");
    EXPECT_EQ(expr_dump("a && &b"), "(&& a (ref b))");
}

TEST(ParserExprs, CastsBindTighterThanMultiplication) {
    EXPECT_EQ(expr_dump("-x as u8 + 1"), "(+ (as (neg x) u8) 1)");
    EXPECT_EQ(expr_dump("a as u8 as i32"), "(as (as a u8) i32)");
    EXPECT_EQ(expr_dump("a * b as f32"), "(* a (as b f32))");
    EXPECT_EQ(expr_dump("p as raw<u8>"), "(as p (raw u8))");
}

TEST(ParserExprs, CallsFieldsAndIndexing) {
    EXPECT_EQ(expr_dump("f(a)(b)"), "(call (call f a) b)");
    EXPECT_EQ(expr_dump("!a.b(1, 2).c[3]"), "(not (index (. (mcall a b 1 2) c) 3))");
    EXPECT_EQ(expr_dump("self.handle == null"), "(== (. self handle) null)");
}

TEST(ParserExprs, MoveIsAnOrdinaryCall) {
    EXPECT_EQ(expr_dump("move(x)"), "(call move x)");
    EXPECT_EQ(expr_dump("consume(move(buffer))"), "(call consume (call move buffer))");
}

TEST(ParserExprs, TryAppliesToTheFollowingPostfixExpression) {
    EXPECT_EQ(expr_dump("try read(\"notes.txt\")"), "(try (call read \"notes.txt\"))");
    EXPECT_EQ(expr_dump("try a.b() + 1"), "(+ (try (mcall a b)) 1)");
}

TEST(ParserExprs, SlicingForms) {
    EXPECT_EQ(expr_dump("a[1]"), "(index a 1)");
    EXPECT_EQ(expr_dump("a[lo:hi]"), "(slice a lo hi)");
    EXPECT_EQ(expr_dump("a[lo:]"), "(slice a lo -)");
    EXPECT_EQ(expr_dump("a[:hi]"), "(slice a - hi)");
    EXPECT_EQ(expr_dump("a[:]"), "(slice a - -)");
    EXPECT_EQ(expr_dump("a[i + 1:n]"), "(slice a (+ i 1) n)");
}

TEST(ParserExprs, Ranges) {
    EXPECT_EQ(expr_dump("a..b"), "(range a b)");
    EXPECT_EQ(expr_dump("a.."), "(range a -)");
    EXPECT_EQ(expr_dump("..b"), "(range - b)");
    EXPECT_EQ(expr_dump("0..n + 1"), "(range 0 (+ n 1))");
    EXPECT_EQ(expr_dump("a = 0..n"), "(= a (range 0 n))");
}

TEST(ParserExprs, Literals) {
    EXPECT_EQ(
        expr_dump("\"s\" + 'c' + null + true + false"),
        "(+ (+ (+ (+ \"s\" 'c') null) true) false)"
    );
    EXPECT_EQ(expr_dump("0xFF + 1.5 + 7u8"), "(+ (+ 0xFF 1.5) 7u8)");
}

TEST(ParserExprs, ArrayLiterals) {
    EXPECT_EQ(expr_dump("[1, 2, 3]"), "(array 1 2 3)");
    EXPECT_EQ(expr_dump("[]"), "(array)");
    EXPECT_EQ(expr_dump("[a, b,]"), "(array a b)");
    EXPECT_EQ(expr_dump("[0u8; 128]"), "(array-repeat 0u8 128)");
    EXPECT_EQ(expr_dump("[x; N + 1]"), "(array-repeat x (+ N 1))");
}

TEST(ParserExprs, StructLiterals) {
    EXPECT_EQ(expr_dump("Vec2 { x: 1.0, y: 2.0 }"), "(lit Vec2 (x 1.0) (y 2.0))");
    EXPECT_EQ(expr_dump("Vec2 { x, y }"), "(lit Vec2 x y)");
    EXPECT_EQ(expr_dump("geo.Vec2 { x: 1 }"), "(lit (. geo Vec2) (x 1))");
    EXPECT_EQ(expr_dump("Empty {}"), "(lit Empty)");
    EXPECT_EQ(expr_dump("Ok(Database { handle: h })"), "(call Ok (lit Database (handle h)))");
}

TEST(ParserExprs, StructLiteralsAreNotAllowedInConditionHeads) {
    EXPECT_EQ(expr_dump("if a == Foo { 1 } else { 2 }"), "(if (== a Foo) (block 1) (block 2))");
    EXPECT_EQ(expr_dump("while x < limit { y }"), "(while (< x limit) (block y))");
    EXPECT_EQ(expr_dump("for i in items { i }"), "(for i items (block i))");
    EXPECT_EQ(expr_dump("match s { _ => 0 }"), "(match s (arm _ 0))");
}

TEST(ParserExprs, ParenthesesRestoreStructLiterals) {
    EXPECT_EQ(expr_dump("if (Foo { a: 1 }) == f { 1 }"), "(if (== (lit Foo (a 1)) f) (block 1))");
    EXPECT_EQ(expr_dump("if g(Foo { a: 1 }) { 1 }"), "(if (call g (lit Foo (a 1))) (block 1))");
}

TEST(ParserExprs, TupleLiteralsDesugarToBuiltinStructLiterals) {
    EXPECT_EQ(expr_dump("(1, 2)"), "(lit (,) (0 1) (1 2))");
    EXPECT_EQ(expr_dump("(a, b, c,)"), "(lit (,,) (0 a) (1 b) (2 c))");
    EXPECT_EQ(expr_dump("((1, 2), 3)"), "(lit (,) (0 (lit (,) (0 1) (1 2))) (1 3))");
    EXPECT_EQ(expr_dump("(1 + 2)"), "(+ 1 2)");
}

TEST(ParserExprs, TupleFieldsAreIndexedByPosition) {
    EXPECT_EQ(expr_dump("t.0"), "(. t 0)");
    EXPECT_EQ(expr_dump("t.0.1"), "(. (. t 0) 1)");
    EXPECT_EQ(expr_dump("t.1.name"), "(. (. t 1) name)");
    EXPECT_EQ(expr_dump("t.0.len()"), "(mcall (. t 0) len)");
    EXPECT_EQ(expr_dump("(a, b).1"), "(. (lit (,) (0 a) (1 b)) 1)");
}

TEST(ParserExprs, TupleNeedsAtLeastTwoElements) {
    EXPECT_FALSE(parse_source("fn t() { let x = (1,); }").ok());
    EXPECT_FALSE(parse_source("fn t() { let x = (1, 2, 3, 4, 5, 6, 7, 8, 9); }").ok());
}

TEST(ParserExprs, StructLiteralsAreAllowedInsideBlocksOfHeadedConstructs) {
    EXPECT_EQ(
        expr_dump("if c { Foo { a: 1 } } else { Foo { a: 2 } }"),
        "(if c (block (lit Foo (a 1))) (block (lit Foo (a 2))))"
    );
}

TEST(ParserExprs, TrailingBlockWithoutParameters) {
    EXPECT_EQ(
        expr_dump("xs.filter() { it > 0 }"),
        "(mcall xs filter (closure () (block (> it 0))))"
    );
}

TEST(ParserExprs, MoveBlockCapturesByValue) {
    EXPECT_EQ(
        expr_dump("xs.each() move { use(it); }"),
        "(mcall xs each (move-closure () (block (call use it))))"
    );
    EXPECT_EQ(expr_dump("each(xs) move { x => x }"), "(call each xs (move-closure (x) (block x)))");
}

TEST(ParserExprs, MoveWithoutBlockIsNotAClosure) {
    EXPECT_EQ(expr_dump("each(xs) + move"), "(+ (call each xs) move)");
}

TEST(ParserExprs, TrailingBlockWithParameters) {
    EXPECT_EQ(
        expr_dump("fold(xs, 0) { acc, x => acc + x }"),
        "(call fold xs 0 (closure (acc x) (block (+ acc x))))"
    );
    EXPECT_EQ(
        expr_dump("each(xs) { x => use(x); }"),
        "(call each xs (closure (x) (block (call use x))))"
    );
}

TEST(ParserExprs, TrailingBlockMayContainStatementsAndReturn) {
    EXPECT_EQ(
        expr_dump("each_pair(xs) { a, b => if b - a > 1 { return a; } }"),
        "(call each_pair xs (closure (a b) (block (if (> (- b a) 1) (block (return a))))))"
    );
    EXPECT_EQ(
        expr_dump("run() { let v = 1; v + 1 }"),
        "(call run (closure () (block (let v - 1) (+ v 1))))"
    );
}

TEST(ParserExprs, TrailingBlockIsNotTakenInConditionHeads) {
    EXPECT_EQ(expr_dump("if xs.any() { 1 }"), "(if (mcall xs any) (block 1))");
    EXPECT_EQ(expr_dump("for x in xs.iter() { x }"), "(for x (mcall xs iter) (block x))");
}

TEST(ParserExprs, ExplicitGenericArgumentsWhenFollowedByCallOrMember) {
    EXPECT_EQ(expr_dump("clamp<i32>(a, b)"), "(call clamp<i32> a b)");
    EXPECT_EQ(expr_dump("x.convert<u8, i32>(1)"), "(mcall x convert<u8,i32> 1)");
    EXPECT_EQ(expr_dump("Vec<i32>.new()"), "(mcall Vec<i32> new)");
}

TEST(ParserExprs, ClosingGenericsSplitsShiftRight) {
    EXPECT_EQ(expr_dump("Vec<Vec<i32>>.new()"), "(mcall Vec<Vec<i32>> new)");
    EXPECT_EQ(expr_dump("Map<K, Vec<V>>.new()"), "(mcall Map<K,Vec<V>> new)");
}

TEST(ParserExprs, LessThanIsAComparisonWithoutGenericShape) {
    EXPECT_EQ(expr_dump("a < b"), "(< a b)");
    EXPECT_EQ(expr_dump("a < b && c > d"), "(&& (< a b) (> c d))");
    EXPECT_EQ(expr_dump("a >> b"), "(>> a b)");
    EXPECT_EQ(expr_dump("i < n()"), "(< i (call n))");
}

TEST(ParserExprs, UnsafeBlockExpression) {
    EXPECT_EQ(expr_dump("unsafe { f() }"), "(unsafe (call f))");
    EXPECT_EQ(
        expr_dump("unsafe { sqlite.sqlite3_open(p, &raw mut h) }"),
        "(unsafe (mcall sqlite sqlite3_open p (refrawmut h)))"
    );
}

TEST(ParserExprs, IfAndMatchAreExpressions) {
    EXPECT_EQ(expr_dump("x + match y { _ => 1 }"), "(+ x (match y (arm _ 1)))");
    EXPECT_EQ(expr_dump("f(if c { 1 } else { 2 })"), "(call f (if c (block 1) (block 2)))");
}

TEST(ParserExprs, NodesCarrySourceSpans) {
    const Parsed parsed = parse_source("fn t() { a + bc }");

    const BlockExpr& body = parsed.first_body();
    const Expr& tail = parsed.ast.exprs[body.tail];

    EXPECT_EQ(tail.span.start, 9U);
    EXPECT_EQ(tail.span.end, 15U);
}

}
