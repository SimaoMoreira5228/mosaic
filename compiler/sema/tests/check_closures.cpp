#include <gtest/gtest.h>

#include "check_fixture.hpp"

namespace mosaic::sema {

namespace {

constexpr const char* apply_decl = "fn apply<F: Fn(i32) -> i32>(x: i32, f: F) -> i32;\n";

const ClosureInfo& closure_at(const Checked& checked, std::uint32_t id) {
    return checked.typed.closures.info(id);
}

}

TEST(Closures, BlockParametersComeFromTheFnBound) {
    const Checked checked(
        std::string(apply_decl) + "fn f() -> i32 { let y = apply(3) { it + 1 }; return y; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("y"), "i32");
    EXPECT_EQ(checked.name_type("it"), "i32");
}

TEST(Closures, NamedParametersAreTypedFromTheBound) {
    const Checked checked(
        "fn fold<F: Fn(i32, i32) -> i32>(xs: slice<i32>, init: i32, f: F) -> i32;\n"
        "fn f(xs: slice<i32>) -> i32 { return fold(xs, 0) { acc, x => acc + x }; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.name_type("acc"), "i32");
    EXPECT_EQ(checked.name_type("x"), "i32");
}

TEST(Closures, ReturnTypeFlowsIntoGenericResult) {
    const Checked checked(
        "fn map<T, R, F: Fn(T) -> R>(x: T, f: F) -> R;\n"
        "fn f() { let s = map(3) { it > 1 }; let n = map(true) { 7u8 }; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("s"), "bool");
    EXPECT_EQ(checked.binding_type("n"), "u8");
}

TEST(Closures, MethodsTakeBlocks) {
    const Checked checked(
        "struct Bag { n: i32; }\n"
        "extend Bag {\n"
        "    pub fn each<F: Fn(i32)>(&self, f: F) {}\n"
        "}\n"
        "fn f(b: &Bag) { b.each() { let doubled = it * 2; }; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("doubled"), "i32");
}

TEST(Closures, ClosureTypeIsRecordedOnTheBlock) {
    const Checked checked(std::string(apply_decl) + "fn f() { apply(3) { it + 1 }; }");

    expect_ok(checked);
    ASSERT_EQ(checked.typed.closures.size(), 1U);
    EXPECT_EQ(checked.show(closure_at(checked, 0).sig), "fn(i32) -> i32");
}

TEST(Closures, FnBoundParametersAreCallable) {
    const Checked checked(
        "fn twice<F: Fn(i32) -> i32>(f: F, x: i32) -> i32 { let y = f(x); return f(y); }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("y"), "i32");
}

TEST(Closures, BoundsAreForwardedThroughGenericCallers) {
    expect_ok(
        std::string(apply_decl) +
        "fn outer<G: Fn(i32) -> i32>(g: G) -> i32 { return apply(1) { it + 2 }; }"
    );
}

TEST(Closures, BorrowCaptureIsTheDefault) {
    const Checked checked(
        std::string(apply_decl) + "fn f(n: i32) -> i32 { return apply(3) { it + n }; }"
    );

    expect_ok(checked);
    const ClosureInfo& info = closure_at(checked, 0);
    EXPECT_FALSE(info.is_move);

    const auto captures = checked.typed.closures.captures_of(info);
    ASSERT_EQ(captures.size(), 1U);
    EXPECT_EQ(captures[0].local, 0U);
    EXPECT_FALSE(captures[0].mutated);
    EXPECT_EQ(checked.show(captures[0].type), "i32");
}

TEST(Closures, MutationMarksTheCaptureMutable) {
    const Checked checked(
        std::string(apply_decl) + "fn f() { var n = 0; var m = 0; apply(3) { n = n + 1; it + m }; }"
    );

    expect_ok(checked);
    const auto captures = checked.typed.closures.captures_of(closure_at(checked, 0));
    ASSERT_EQ(captures.size(), 2U);
    EXPECT_TRUE(captures[0].mutated);
    EXPECT_FALSE(captures[1].mutated);
}

TEST(Closures, MutableBorrowThroughMethodCountsAsMutation) {
    const Checked checked(
        std::string(apply_decl) +
        "struct Counter { n: i32; }\n"
        "extend Counter { pub fn bump(&mut self) {} }\n"
        "fn f() { var c = Counter { n: 0 }; apply(3) { c.bump(); it }; }"
    );

    expect_ok(checked);
    const auto captures = checked.typed.closures.captures_of(closure_at(checked, 0));
    ASSERT_EQ(captures.size(), 1U);
    EXPECT_TRUE(captures[0].mutated);
}

TEST(Closures, MoveBlocksAreRecorded) {
    const Checked checked(
        std::string(apply_decl) + "fn f(n: i32) -> i32 { return apply(3) move { it + n }; }"
    );

    expect_ok(checked);
    EXPECT_TRUE(closure_at(checked, 0).is_move);
    EXPECT_EQ(checked.typed.closures.captures_of(closure_at(checked, 0)).size(), 1U);
}

TEST(Closures, NestedBlocksCaptureThroughEveryLevel) {
    const Checked checked(
        std::string(apply_decl) +
        "fn f(a: i32, b: i32) -> i32 {\n"
        "    return apply(1) { let inner = apply(2) { it + a + b }; inner + a };\n"
        "}"
    );

    expect_ok(checked);
    ASSERT_EQ(checked.typed.closures.size(), 2U);

    const auto inner = checked.typed.closures.captures_of(closure_at(checked, 0));
    EXPECT_EQ(inner.size(), 2U);

    const auto outer = checked.typed.closures.captures_of(closure_at(checked, 1));
    EXPECT_EQ(outer.size(), 2U);
}

TEST(Closures, BlockWithoutCapturesHasEmptyEnvironment) {
    const Checked checked(std::string(apply_decl) + "fn f() { apply(3) { it }; }");

    expect_ok(checked);
    EXPECT_TRUE(checked.typed.closures.captures_of(closure_at(checked, 0)).empty());
}

TEST(Closures, ReturnInsideBlockTargetsTheEnclosingFunction) {
    expect_ok(
        std::string(apply_decl) +
        "fn f() -> i32 { apply(3) { if it > 1 { return 9; } it }; return 0; }"
    );
}

TEST(Closures, BlockArityMustMatchTheBound) {
    expect_errors(std::string(apply_decl) + "fn f() { apply(3) { a, b => a }; }", {"E-TYPE-ARITY"});
}

TEST(Closures, ImplicitItNeedsASingleArgument) {
    expect_errors(
        "fn pair<F: Fn(i32, i32) -> i32>(f: F) -> i32;\nfn f() { pair() { it }; }",
        {"E-TYPE-ARITY"}
    );
}

TEST(Closures, BodyTypeMustMatchTheReturnType) {
    expect_errors(std::string(apply_decl) + "fn f() { apply(3) { true }; }", {"E-TYPE-MISMATCH"});
}

TEST(Closures, BlockNeedsAnFnBoundParameter) {
    expect_errors("fn plain(x: i32, y: i32);\nfn f() { plain(1) { it }; }", {"E-TYPE-BLOCK-PARAM"});
}

TEST(Closures, FunctionPointerParametersDoNotTakeBlocks) {
    expect_errors(
        "fn takes(f: fn(i32) -> i32);\nfn f() { takes() { it }; }",
        {"E-TYPE-BLOCK-PARAM"}
    );
}

TEST(Closures, BlockNeedsAParameterSlot) {
    expect_errors("fn nop();\nfn f() { nop() { 1 }; }", {"E-TYPE-ARITY"});
}

TEST(Closures, ExplicitArgumentCountExcludesTheBlock) {
    expect_errors(std::string(apply_decl) + "fn f() { apply(1, 2) { it }; }", {"E-TYPE-ARITY"});
}

TEST(Closures, NonCallableArgumentsFailTheFnBound) {
    expect_errors(std::string(apply_decl) + "fn f() { apply(1, 4); }", {"E-TYPE-BOUND"});
}

TEST(Closures, JumpsCannotLeaveABlock) {
    expect_errors(
        std::string(apply_decl) + "fn f() { loop { apply(3) { break; }; } }",
        {"E-TYPE-JUMP"}
    );
}

TEST(Closures, LoopsInsideBlocksStillWork) {
    expect_ok(std::string(apply_decl) + "fn f() { apply(3) { loop { break; } it }; }");
}

TEST(Closures, UnboundedGenericsAreNotCallable) {
    expect_errors("fn bad<T>(f: T) { f(1); }", {"E-TYPE-NOT-CALLABLE"});
}

TEST(Closures, ImmutableCapturesCannotBeAssigned) {
    expect_errors(
        std::string(apply_decl) + "fn f() { let n = 0; apply(3) { n = 1; it }; }",
        {"E-TYPE-MUTABILITY"}
    );
}

TEST(Closures, OpaqueCalleesStillCheckTheirBlocks) {
    expect_errors("fn f(xs: slice<i32>) { xs.filter() { missing }; }", {"E-RESOLVE-UNRESOLVED"});
}

TEST(Closures, FnOnceBoundAcceptsAMoveBlockWithALinearCapture) {
    const Checked checked(
        "@linear struct File { handle: i32; }\n"
        "fn dispose(file: File);\n"
        "fn run<F: Linear + FnOnce(i32) -> i32>(value: i32, f: F) -> i32 { return f(value); }\n"
        "fn f(file: File) { run(1) move { dispose(file); it }; }"
    );

    expect_ok(checked);
    const ClosureInfo& info = closure_at(checked, 0);
    EXPECT_TRUE(info.is_once);
    EXPECT_TRUE(info.is_move);
    EXPECT_EQ(checked.show(info.sig), "fn_once(i32) -> i32");
}

TEST(Closures, FnOnceWithALinearCaptureNeedsTheLinearBound) {
    expect_errors(
        "@linear struct File { handle: i32; }\n"
        "fn dispose(file: File);\n"
        "fn run<F: FnOnce(i32) -> i32>(value: i32, f: F) -> i32 { return f(value); }\n"
        "fn f(file: File) { run(1) move { dispose(file); it }; }",
        {"E-TYPE-LINEAR"}
    );
}

TEST(Closures, FnBoundSatisfiesFnOnceButNotTheReverse) {
    expect_ok(
        "fn once<F: FnOnce(i32) -> i32>(f: F) -> i32 { return f(1); }\n"
        "fn wrap<G: Fn(i32) -> i32>(g: G) -> i32 { return once(g); }"
    );
    expect_errors(
        "fn call<F: Fn(i32) -> i32>(f: F) -> i32 { return f(1); }\n"
        "fn bad<G: FnOnce(i32) -> i32>(g: G) -> i32 { return call(g); }",
        {"E-TYPE-BOUND"}
    );
}

TEST(Closures, FnOnceCallsConsumeTheCalleeButSemaAllowsTheBody) {
    expect_ok(
        "fn twice<F: Linear + FnOnce(i32) -> i32>(f: F, x: i32) -> i32 {"
        " let y = f(x); return f(y); }"
    );
}

}
