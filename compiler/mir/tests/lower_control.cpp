#include <gtest/gtest.h>

#include "lower_fixture.hpp"

namespace mosaic::mir {

namespace {

const char* shapes = "enum Shape { Circle(f32), Rect { w: f32, h: f32 }, Empty }\n";

}

TEST(LowerControl, TryConvertsErrorsThroughFrom) {
    const Lowered lowered(
        "enum IoError { NotFound }\n"
        "enum AppError { Io(IoError), Other }\n"
        "extend AppError : From<IoError> {\n"
        "    static fn from(e: IoError) -> AppError { return AppError.Io(e); }\n"
        "}\n"
        "fn read() -> Result<u8, IoError>;\n"
        "fn run() -> Result<u8, AppError> { let v = try read(); return Ok(v); }"
    );
    expect_valid(lowered);

    const std::string text = lowered.text("run");
    EXPECT_TRUE(Lowered::has(text, ".from(move "));
    EXPECT_EQ(Lowered::count(text, "call "), 2U);
}

TEST(LowerControl, TryWithoutConversionCallsNothingExtra) {
    const Lowered lowered(
        "enum IoError { NotFound }\n"
        "fn read() -> Result<u8, IoError>;\n"
        "fn run() -> Result<u8, IoError> { let v = try read(); return Ok(v); }"
    );
    expect_valid(lowered);
    EXPECT_EQ(Lowered::count(lowered.text("run"), "call "), 1U);
}

TEST(LowerControl, IfElseBranchesOnABool) {
    const Lowered lowered("fn f(a: bool) -> i32 { return if a { 1 } else { 2 }; }");
    expect_valid(lowered);
    EXPECT_EQ(Lowered::terminators<Branch>(*lowered.find("f")), 1U);
}

TEST(LowerControl, ShortCircuitUsesBranches) {
    const Lowered lowered("fn f(a: bool, b: bool) -> bool { return a && b; }");
    expect_valid(lowered);
    EXPECT_EQ(Lowered::terminators<Branch>(*lowered.find("f")), 2U);
}

TEST(LowerControl, WhileLoopsBackToItsHead) {
    const Lowered lowered("fn f() { var i = 0; while i < 3 { i += 1; } }");
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_TRUE(Lowered::has(text, "Lt(copy _1, const 3_i32)"));
    EXPECT_GE(Lowered::count(text, "goto -> bb1"), 2U);
}

TEST(LowerControl, LoopBreakCarriesAValue) {
    const Lowered lowered("fn f() -> i32 { return loop { break 7; }; }");
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "const 7_i32"));
}

TEST(LowerControl, LabeledBreakAndContinueTargetOuterLoops) {
    const Lowered lowered(
        "fn f() { 'outer: for i in 0..3 { loop { if i > 1 { break 'outer; } continue 'outer; } } }"
    );
    expect_valid(lowered);
}

TEST(LowerControl, ForOverARangeCounts) {
    const Lowered lowered("fn f() -> i32 { var s = 0; for i in 0..4 { s = s + i; } return s; }");
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "Add(copy _"));
}

TEST(LowerControl, ForOverASliceIndexesWithoutChecks) {
    const Lowered lowered(
        "fn f(xs: slice<i32>) -> i32 { var s = 0; for x in xs { s += x; } return s; }"
    );
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_TRUE(Lowered::has(text, "len(_1)"));
    EXPECT_TRUE(Lowered::has(text, "unchecked"));
}

TEST(LowerControl, ForOverACollectionReferenceViewsItsElements) {
    const Lowered lowered(
        "struct Bag { data: raw<i32>; length: usize;\n"
        "    pub fn as_slice(&self) -> slice<i32>; }\n"
        "fn f(bag: &Bag) -> i32 { var s = 0; for x in bag { s += *x; } return s; }"
    );
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_EQ(Lowered::count(text, "call Bag.as_slice("), 1U);
    EXPECT_TRUE(Lowered::has(text, "len(_"));
    EXPECT_TRUE(Lowered::has(text, "= &_"));
}

TEST(LowerControl, ForOverAnIteratorCallsNextUntilNone) {
    const Lowered lowered(
        "module std.core.iter;\n"
        "interface Iterator<Item> { fn next(&mut self) -> Option<Item>; }\n"
        "struct Countdown : Iterator<i32> { left: i32; pub fn next(&mut self) -> Option<i32>; }\n"
        "fn f(c: Countdown) -> i32 { var s = 0; for x in c { s += x; } return s; }"
    );
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_EQ(Lowered::count(text, "call Countdown.next("), 1U);
    EXPECT_TRUE(Lowered::has(text, "discriminant("));
    EXPECT_TRUE(Lowered::has(text, "&mut _"));
}

TEST(LowerControl, MatchSwitchesOnTheDiscriminant) {
    const Lowered lowered(
        std::string(shapes) +
        "fn f(s: Shape) -> f32 { return match s { Shape.Circle(r) => r, "
        "Shape.Rect { w, h } => w * h, Shape.Empty => 0.0 }; }"
    );
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_EQ(Lowered::count(text, "= discriminant(_1)"), 3U);
    EXPECT_TRUE(Lowered::has(text, "(_1 as 0).0"));
    EXPECT_TRUE(Lowered::has(text, "(_1 as 1).1"));
    EXPECT_TRUE(Lowered::has(text, "unreachable;"));
}

TEST(LowerControl, MatchThroughReferencesDerefs) {
    const Lowered lowered(
        std::string(shapes) +
        "fn f(s: &Shape) -> u8 { return match s { Shape.Empty => 0, _ => 1 }; }"
    );
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "discriminant((*_1))"));
}

TEST(LowerControl, MatchGuardsFallThroughToTheNextArm) {
    const Lowered lowered("fn f(n: i32) -> i32 { return match n { x if x > 10 => 1, _ => 2 }; }");
    expect_valid(lowered);
    EXPECT_GE(Lowered::terminators<Branch>(*lowered.find("f")), 1U);
}

TEST(LowerControl, OrPatternsShareOneBody) {
    const Lowered lowered("fn f(n: i32) -> i32 { return match n { 1 | 2 | 3 => 1, _ => 0 }; }");
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_TRUE(Lowered::has(text, "1: bb"));
    EXPECT_TRUE(Lowered::has(text, "2: bb"));
    EXPECT_TRUE(Lowered::has(text, "3: bb"));
}

TEST(LowerControl, OrPatternsWithBindingsRecordTheChoice) {
    const Lowered lowered(
        std::string(shapes) +
        "fn f(a: Shape) -> f32 { return match a { Shape.Circle(r) | Shape.Rect { w: r, h: _ } => "
        "r, "
        "_ => 0.0 }; }"
    );
    expect_valid(lowered);
}

TEST(LowerControl, LiteralPatternsSwitchOnTheValue) {
    const Lowered lowered(
        "fn f(c: char, b: bool) -> i32 { match b { true => 1, false => 0 }; return match c { 'a' "
        "=> 1, _ => 2 }; }"
    );
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "[97: bb"));
}

TEST(LowerControl, IfLetTestsThePattern) {
    const Lowered lowered(
        "fn f(o: Option<i32>) -> i32 { if let Some(x) = o { return x; } return 0; }"
    );
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "(_1 as 0).0"));
}

TEST(LowerControl, WhileLetLoops) {
    const Lowered lowered(
        "fn next() -> Option<i32>;\nfn f() { while let Some(x) = next() { let y = x; } }"
    );
    expect_valid(lowered);
}

TEST(LowerControl, TryBranchesOnTheResultDiscriminant) {
    const Lowered lowered(
        "enum E { Bad }\n"
        "fn read() -> Result<i32, E>;\n"
        "fn f() -> Result<i32, E> { let v = try read(); return Ok(v); }"
    );
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_TRUE(Lowered::has(text, "discriminant(_2)"));
    EXPECT_TRUE(Lowered::has(text, "Result<i32, E>::Err { move (_2 as 1).0 }"));
    EXPECT_TRUE(Lowered::has(text, "_1 = copy (_2 as 0).0"));
    EXPECT_EQ(Lowered::terminators<Return>(*lowered.find("f")), 2U);
}

TEST(LowerControl, TryOnOptionReturnsNone) {
    const Lowered lowered(
        "fn get() -> Option<i32>;\n"
        "fn f() -> Option<i32> { let v = try get(); return Some(v); }"
    );
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "Option<i32>::None {"));
}

TEST(LowerControl, ReturnInsideNestedLoopsExitsOnce) {
    const Lowered lowered("fn f() -> i32 { loop { loop { return 3; } } }");
    expect_valid(lowered);
    EXPECT_EQ(Lowered::terminators<Return>(*lowered.find("f")), 1U);
}

TEST(LowerControl, DefaultBindingThroughOptionReferenceBorrowsPayload) {
    const Lowered lowered(
        "struct Name { size: usize; }\n"
        "enum Value { Text(Name), Number(i64) }\n"
        "fn length_of(value: Option<&Value>) -> usize {\n"
        "    return match value {\n"
        "        Some(Value.Text(name)) => name.size,\n"
        "        _ => 0,\n"
        "    };\n"
        "}"
    );
    expect_valid(lowered);

    const std::string text = lowered.text("length_of");
    EXPECT_TRUE(Lowered::has(text, "= &((*(_1 as 0).0) as 0).0"));
    EXPECT_TRUE(Lowered::has(text, "copy (*_2).0"));
    EXPECT_FALSE(Lowered::has(text, "move ((*(_1 as 0).0)"));
}

}
