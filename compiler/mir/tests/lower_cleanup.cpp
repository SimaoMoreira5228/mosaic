#include <gtest/gtest.h>

#include <string>

#include "lower_fixture.hpp"

namespace mosaic::mir {

namespace {

const char* prelude = "enum E { Bad }\n"
                      "fn log(m: string_view);\n"
                      "fn fail() -> Result<void, E>;\n"
                      "fn cond() -> bool;\n"
                      "struct Res { n: i32; fn drop(&mut self) {} }\n";

std::string with(const std::string& body) {
    return std::string(prelude) + body;
}

}

TEST(LowerCleanup, DeferRunsOnFallthrough) {
    const Lowered lowered(with("fn f() { defer log(\"a\"); }"));
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_EQ(Lowered::count(text, "register defer #0"), 1U);
    EXPECT_EQ(Lowered::count(text, "run defer #0"), 1U);
    EXPECT_TRUE(Lowered::has(text, "call log("));
}

TEST(LowerCleanup, DeferRunsOnEveryReturnPath) {
    const Lowered lowered(with("fn f() { defer log(\"a\"); if cond() { return; } log(\"b\"); }"));
    expect_valid(lowered);
    EXPECT_EQ(Lowered::count(lowered.text("f"), "run defer #0"), 2U);
}

TEST(LowerCleanup, DeferIsLifo) {
    const Lowered lowered(with("fn f() { defer log(\"first\"); defer log(\"second\"); }"));
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_LT(text.find("run defer #1"), text.find("run defer #0"));
}

TEST(LowerCleanup, DeferredCallOperandsAreCapturedAtRegistration) {
    const Lowered lowered(
        "fn use_it(n: i32);\n"
        "fn f() { var n = 1; defer use_it(n); n = 2; }"
    );
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_LT(text.find("= copy _1;"), text.find("register defer #0"));
    EXPECT_LT(text.find("register defer #0"), text.find("_1 = const 2_i32"));
    EXPECT_TRUE(Lowered::has(text, "call use_it(copy _"));
}

TEST(LowerCleanup, DeferBlocksRunWhenLeavingTheScope) {
    const Lowered lowered(
        with("fn f() { { defer { log(\"inner\"); } log(\"body\"); } log(\"after\"); }")
    );
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_LT(text.find("run defer #0"), text.find("const \"after\""));
}

TEST(LowerCleanup, BreakAndContinueRunLoopScopedDefers) {
    const Lowered lowered(with(
        "fn f() { loop { defer log(\"tick\"); if cond() { break; } if cond() { continue; } } }"
    ));
    expect_valid(lowered);
    EXPECT_EQ(Lowered::count(lowered.text("f"), "run defer #0"), 3U);
}

TEST(LowerCleanup, OuterDefersSurviveBreak) {
    const Lowered lowered(
        with("fn f() { defer log(\"outer\"); loop { defer log(\"inner\"); break; } }")
    );
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_EQ(Lowered::count(text, "run defer #1"), 1U);
    EXPECT_EQ(Lowered::count(text, "run defer #0"), 1U);
}

TEST(LowerCleanup, ErrdeferOnlyRunsOnErrorEdges) {
    const Lowered lowered(
        with("fn f() -> Result<void, E> { errdefer log(\"undo\"); try fail(); return Ok(); }")
    );
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_EQ(Lowered::count(text, "run errdefer #0"), 1U);
    EXPECT_EQ(Lowered::count(text, "discharge errdefer #0"), 1U);
}

TEST(LowerCleanup, ReturningErrRunsErrdefer) {
    const Lowered lowered(
        with("fn f() -> Result<void, E> { errdefer log(\"undo\"); return Err(E.Bad); }")
    );
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_EQ(Lowered::count(text, "run errdefer #0"), 1U);
    EXPECT_EQ(Lowered::count(text, "discharge errdefer #0"), 0U);
}

TEST(LowerCleanup, ReturningOkSkipsErrdefer) {
    const Lowered lowered(
        with("fn f() -> Result<void, E> { errdefer log(\"undo\"); return Ok(); }")
    );
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_EQ(Lowered::count(text, "run errdefer #0"), 0U);
    EXPECT_EQ(Lowered::count(text, "discharge errdefer #0"), 1U);
}

TEST(LowerCleanup, ReturningUnknownResultsDecidesAtRuntime) {
    const Lowered lowered(
        with("fn f() -> Result<void, E> { errdefer log(\"undo\"); return fail(); }")
    );
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_TRUE(Lowered::has(text, "discriminant(_0)"));
    EXPECT_EQ(Lowered::count(text, "run errdefer #0"), 1U);
    EXPECT_EQ(Lowered::count(text, "discharge errdefer #0"), 1U);
}

TEST(LowerCleanup, TryErrorEdgeRunsEveryPendingCleanup) {
    const Lowered lowered(with(
        "fn f() -> Result<void, E> { defer log(\"a\"); errdefer log(\"b\"); try fail(); return "
        "Ok(); }"
    ));
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_EQ(Lowered::count(text, "run defer #0"), 2U);
    EXPECT_EQ(Lowered::count(text, "run errdefer #1"), 1U);
}

TEST(LowerCleanup, TrapsDoNotRunDefers) {
    const Lowered lowered(with("fn f(a: i32) -> i32 { defer log(\"a\"); return a + 1; }"));
    expect_valid(lowered);

    const Body* body = lowered.find("f");
    ASSERT_NE(body, nullptr);
    for (const BasicBlock& block : body->blocks) {
        if (std::holds_alternative<Trap>(block.terminator.data)) {
            EXPECT_TRUE(body->statements_of(block).empty());
        }
    }
}

TEST(LowerCleanup, ControlFlowInsideDeferIsRejected) {
    const Lowered returns(with("fn f() { defer { return; } }"));
    EXPECT_EQ(returns.codes(), std::vector<std::string>{"E-MIR-DEFER-CONTROL"});

    const Lowered breaks(with("fn f() { loop { defer { break; } } }"));
    EXPECT_EQ(breaks.codes(), std::vector<std::string>{"E-MIR-DEFER-CONTROL"});

    const Lowered tries(with("fn f() -> Result<void, E> { defer { try fail(); } return Ok(); }"));
    EXPECT_EQ(tries.codes(), std::vector<std::string>{"E-MIR-DEFER-CONTROL"});
}

TEST(LowerCleanup, LoopsInsideDeferBlocksMayBreak) {
    const Lowered lowered(with("fn f() { defer { loop { break; } } }"));
    expect_valid(lowered);
}

TEST(LowerCleanup, DropTypesGetDropIfAvailableAtScopeExit) {
    const Lowered lowered(with("fn f() { let r = Res { n: 1 }; }"));
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_TRUE(Lowered::has(text, "register drop #0"));
    EXPECT_TRUE(Lowered::has(text, "drop_if_available(_1)"));
}

TEST(LowerCleanup, DropRunsOnEarlyReturns) {
    const Lowered lowered(with("fn f() { let r = Res { n: 1 }; if cond() { return; } }"));
    expect_valid(lowered);
    EXPECT_EQ(Lowered::count(lowered.text("f"), "drop_if_available(_1)"), 2U);
}

TEST(LowerCleanup, ParametersWithDropAreDroppedAtExit) {
    const Lowered lowered(with("fn f(r: Res) {}"));
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "drop_if_available(_1)"));
}

TEST(LowerCleanup, AggregatesHoldingDropTypesAreDropped) {
    const Lowered lowered(with(
        "struct Holder { res: Res; n: i32; }\n"
        "enum Slot { Empty, Full(Res) }\n"
        "fn f() { let h = Holder { res: Res { n: 1 }, n: 2 }; }\n"
        "fn g() { let s = Slot.Empty; }\n"
        "fn h() { let a = [Res { n: 1 }]; }\n"
        "fn i(o: Option<Res>) {}\n"
    ));
    expect_valid(lowered);

    EXPECT_TRUE(Lowered::has(lowered.text("f"), "drop_if_available(_1)"));
    EXPECT_TRUE(Lowered::has(lowered.text("g"), "drop_if_available(_1)"));
    EXPECT_TRUE(Lowered::has(lowered.text("h"), "drop_if_available(_1)"));
    EXPECT_TRUE(Lowered::has(lowered.text("i"), "drop_if_available(_1)"));
}

TEST(LowerCleanup, CopyAggregatesAreNotDropped) {
    const Lowered lowered(with("struct Plain { n: i32; }\nfn f() { let p = Plain { n: 1 }; }"));
    expect_valid(lowered);
    EXPECT_FALSE(Lowered::has(lowered.text("f"), "drop_if_available"));
}

TEST(LowerCleanup, UnboundTemporariesAreDroppedAtTheEndOfTheStatement) {
    const Lowered lowered(with("fn make() -> Res;\nfn f() { make(); log(\"after\"); }"));
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_TRUE(Lowered::has(text, "drop_if_available"));
    EXPECT_LT(text.find("drop_if_available"), text.find("call log("));
}

TEST(LowerCleanup, AssignmentDropsTheOldValueFirst) {
    const Lowered lowered(with("fn f() { var r = Res { n: 1 }; r = Res { n: 2 }; }"));
    expect_valid(lowered);
    EXPECT_EQ(Lowered::count(lowered.text("f"), "drop_if_available(_1)"), 2U);
}

TEST(LowerCleanup, DestructuringForgetsTheConsumedValue) {
    const Lowered lowered(with(
        "struct Pair { a: Res; b: Res; }\n"
        "fn f(p: Pair) { let Pair { a, b: _ } = p; }"
    ));
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "forget(_1)"));
}

TEST(LowerCleanup, LinearValuesAreCheckedNotDropped) {
    const Lowered lowered(with(
        "@linear struct Token { id: i32; }\n"
        "fn f() { let t = Token { id: 1 }; }\n"
        "fn g(t: Token) {}\n"
        "fn h() { let t = Token { id: 1 }; if cond() { return; } }\n"
    ));
    expect_valid(lowered);

    EXPECT_TRUE(Lowered::has(lowered.text("f"), "require_consumed(_1)"));
    EXPECT_FALSE(Lowered::has(lowered.text("f"), "drop_if_available"));
    EXPECT_TRUE(Lowered::has(lowered.text("g"), "require_consumed(_1)"));
    EXPECT_EQ(Lowered::count(lowered.text("h"), "require_consumed(_1)"), 2U);
}

TEST(LowerCleanup, ContainersOfLinearValuesNeverGetGlue) {
    const Lowered lowered(with(
        "@linear struct Token { id: i32; }\n"
        "struct Holder { res: Res; token: Token; }\n"
        "fn f(h: Holder) {}\n"
        "fn g(o: Option<Token>) {}\n"
    ));
    expect_valid(lowered);

    EXPECT_TRUE(Lowered::has(lowered.text("f"), "require_consumed(_1)"));
    EXPECT_FALSE(Lowered::has(lowered.text("f"), "drop_if_available"));
    EXPECT_TRUE(Lowered::has(lowered.text("g"), "require_consumed(_1)"));
}

TEST(LowerCleanup, OverwritingALinearPlaceRequiresItToBeConsumed) {
    const Lowered lowered(with(
        "@linear struct Token { id: i32; }\n"
        "fn make() -> Token;\n"
        "fn f() { var t = make(); t = make(); }\n"
    ));
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "require_consumed_before_write(_1)"));
}

TEST(LowerCleanup, BlockLocalsDieAtTheEndOfTheirBlock) {
    const Lowered lowered(with("fn f() { { let inner = 3; let other = 4; } }"));
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_EQ(Lowered::count(text, "storage_dead("), 2U);
    EXPECT_LT(text.find("storage_dead(_2)"), text.find("storage_dead(_1)"));
}

TEST(LowerCleanup, FunctionLevelLocalsNeedNoStorageMarker) {
    const Lowered lowered(with("fn f() { let outer = 3; }"));
    expect_valid(lowered);
    EXPECT_EQ(Lowered::count(lowered.text("f"), "storage_dead("), 0U);
}

TEST(LowerCleanup, BreakAndContinueEndTheStorageOfLoopLocals) {
    const Lowered lowered(
        with("fn f() { loop { let inner = 1; if cond() { break; } if cond() { continue; } } }")
    );
    expect_valid(lowered);
    EXPECT_EQ(Lowered::count(lowered.text("f"), "storage_dead("), 3U);
}

TEST(LowerCleanup, PatternBindingsDieWithTheirArm) {
    const Lowered lowered(
        with("fn f(p: Option<i32>) { match p { Some(value) => { log(\"x\"); } None => {} } }")
    );
    expect_valid(lowered);
    EXPECT_EQ(Lowered::count(lowered.text("f"), "storage_dead("), 1U);
}

TEST(LowerCleanup, ReturnsDoNotMarkStorage) {
    const Lowered lowered(with("fn f() { { let inner = 1; if cond() { return; } } }"));
    expect_valid(lowered);
    EXPECT_EQ(Lowered::count(lowered.text("f"), "storage_dead("), 1U);
}

}
