#include <gtest/gtest.h>

#include "lower_fixture.hpp"

namespace mosaic::mir {

namespace {

constexpr const char* apply_decl = "fn apply<F: Fn(i32) -> i32>(x: i32, f: F) -> i32;\n";

std::string with_apply(const char* body) {
    return std::string(apply_decl) + body;
}

const Body* closure_body(const Lowered& lowered, std::size_t nth) {
    for (const Body& body : lowered.mir.bodies) {
        if (body.kind == BodyKind::Closure && nth-- == 0) {
            return &body;
        }
    }
    return nullptr;
}

}

TEST(LowerClosures, EveryBlockBecomesItsOwnBody) {
    const Lowered lowered(with_apply("fn f(x: i32) -> i32 { return apply(x) { it + 1 }; }"));
    expect_valid(lowered);

    const Body* body = closure_body(lowered, 0);
    ASSERT_NE(body, nullptr);
    EXPECT_EQ(body->kind, BodyKind::Closure);
    EXPECT_EQ(body->arg_count, 2U);
    EXPECT_EQ(lowered.interner.resolve(body->name), "f");
    EXPECT_EQ(closure_body(lowered, 1), nullptr);
}

TEST(LowerClosures, BorrowCapturesAreBuiltFromSharedBorrows) {
    const Lowered lowered(with_apply("fn f(n: i32) -> i32 { return apply(1) { it + n }; }"));
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_TRUE(Lowered::has(text, "= &_1;"));
    EXPECT_TRUE(Lowered::has(text, "closure#0 { copy _"));
    EXPECT_TRUE(Lowered::has(text, "apply::<F = closure#0>"));
}

TEST(LowerClosures, MutatedCapturesAreBorrowedMutably) {
    const Lowered lowered(
        with_apply("fn f() -> i32 { var n = 0; apply(1) { n = n + 1; it }; return n; }")
    );
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_TRUE(Lowered::has(text, "= &mut _1;"));
    EXPECT_TRUE(Lowered::has(text, "closure#0 { move _"));
}

TEST(LowerClosures, MoveBlocksStoreValuesInTheEnvironment) {
    const Lowered lowered(with_apply("fn f(n: i32) -> i32 { return apply(1) move { it + n }; }"));
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "closure#0 { copy _1 }"));
}

TEST(LowerClosures, MoveBlocksMoveNonCopyValues) {
    const Lowered lowered(with_apply(
        "struct Buf { n: i32; pub fn size(&self) -> i32; }\n"
        "fn f(b: Buf) -> i32 { return apply(1) move { b.size() }; }"
    ));
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "closure#0 { move _1 }"));
}

TEST(LowerClosures, BodiesReachCapturesThroughTheEnvironment) {
    const Lowered lowered(with_apply("fn f(n: i32) -> i32 { return apply(1) { it + n }; }"));
    expect_valid(lowered);

    const Body* body = closure_body(lowered, 0);
    ASSERT_NE(body, nullptr);

    const std::string text = dump(*body, lowered.env());
    EXPECT_TRUE(Lowered::has(text, "copy (*(*_1).0)"));
    EXPECT_TRUE(Lowered::has(text, "_1: &mut closure#0"));
}

TEST(LowerClosures, MovedCapturesAreReadFromTheEnvironmentDirectly) {
    const Lowered lowered(with_apply("fn f(n: i32) -> i32 { return apply(1) move { it + n }; }"));
    expect_valid(lowered);

    const Body* body = closure_body(lowered, 0);
    ASSERT_NE(body, nullptr);
    EXPECT_TRUE(Lowered::has(dump(*body, lowered.env()), "copy (*_1).0"));
}

TEST(LowerClosures, BodiesAssignAndReturnThroughCaptures) {
    const Lowered lowered(
        with_apply("fn f() -> i32 { var n = 0; apply(1) { n = it; it }; return n; }")
    );
    expect_valid(lowered);

    const Body* body = closure_body(lowered, 0);
    ASSERT_NE(body, nullptr);
    EXPECT_TRUE(Lowered::has(dump(*body, lowered.env()), "(*(*_1).0) = copy _2;"));
}

TEST(LowerClosures, NestedBlocksCaptureThroughTheOuterEnvironment) {
    const Lowered lowered(
        with_apply("fn f(a: i32) -> i32 { return apply(1) { apply(it) { it + a } }; }")
    );
    expect_valid(lowered);

    const Body* outer = closure_body(lowered, 0);
    const Body* inner = closure_body(lowered, 1);
    ASSERT_NE(outer, nullptr);
    ASSERT_NE(inner, nullptr);
    EXPECT_TRUE(Lowered::has(dump(*outer, lowered.env()), "= &(*(*_1).0);"));
}

TEST(LowerClosures, GenericCalleesCallTheirBlocksIndirectly) {
    const Lowered lowered(
        "fn twice<F: Fn(i32) -> i32>(f: F, x: i32) -> i32 { let y = f(x); return f(y); }"
    );
    expect_valid(lowered);

    const std::string text = lowered.text("twice");
    EXPECT_EQ(Lowered::count(text, "call (copy _1)("), 2U);
}

TEST(LowerClosures, MethodsReceiveBlocksAsTheLastArgument) {
    const Lowered lowered(
        "struct Bag { n: i32; }\n"
        "extend Bag { pub fn each<F: Fn(i32)>(&self, f: F) {} }\n"
        "fn f(b: &Bag) { b.each() { it; }; }"
    );
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), ".each::<F = closure#0>"));
}

TEST(LowerClosures, BlocksInsideTestsAndConstantsAreLowered) {
    const Lowered lowered(with_apply("test \"blocks\" { apply(1) { it }; }"));
    expect_valid(lowered);
    EXPECT_NE(closure_body(lowered, 0), nullptr);
}

TEST(LowerClosures, BlocksReadFieldsOfSelfThroughTheEnvironment) {
    const Lowered lowered(with_apply(
        "struct Counter {\n"
        "    total: i32;\n"
        "    pub fn add_all(&mut self, n: i32) -> i32 {\n"
        "        return apply(n) { total = total + it; self.total };\n"
        "    }\n"
        "}"
    ));
    expect_valid(lowered);

    const Body* body = closure_body(lowered, 0);
    ASSERT_NE(body, nullptr);
    EXPECT_TRUE(Lowered::has(dump(*body, lowered.env()), "(*(*(*_1).0)).0 = copy _"));
}

TEST(LowerClosures, StructShorthandReadsCapturedVariables) {
    const Lowered lowered(with_apply(
        "struct Pair { a: i32; b: i32; }\n"
        "fn f(b: i32) -> i32 { return apply(1) { let p = Pair { a: it, b }; p.a }; }"
    ));
    expect_valid(lowered);

    const Body* body = closure_body(lowered, 0);
    ASSERT_NE(body, nullptr);
    EXPECT_TRUE(Lowered::has(dump(*body, lowered.env()), "Pair { copy _2, copy (*(*_1).0) }"));
}

TEST(LowerClosures, EnvironmentsOfCopyCapturesAreCopy) {
    const Lowered lowered(with_apply("fn f(n: i32) -> i32 { return apply(1) { it + n }; }"));
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "copy _"));
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "apply::<F = closure#0>(const 1_i32, copy _"));
}

TEST(LowerClosures, EnvironmentsHoldingMutableBorrowsAreMoved) {
    const Lowered lowered(with_apply("fn f() { var n = 0; apply(1) { n = it; it }; }"));
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "apply::<F = closure#0>(const 1_i32, move _"));
}

TEST(LowerClosures, ReturnInsideABlockLowersToAnEarlyReturn) {
    const Lowered lowered(with_apply("fn f() -> i32 { apply(1) { return 2; }; return 0; }"));

    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "early_enter("));
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "early_pending"));
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "early_leave"));
}

TEST(LowerClosures, TryInsideABlockLowersToAnEarlyReturn) {
    const Lowered lowered(
        "enum Failure { Failed }\n"
        "fn step() -> Result<i32, Failure>;\n"
        "fn run<F: Fn(i32) -> i32>(f: F);\n"
        "fn f() -> Result<void, Failure> { run() { try step(); it }; return Ok(); }"
    );

    expect_valid(lowered);

    const Body* closure = closure_body(lowered, 0);
    ASSERT_NE(closure, nullptr);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "early_enter("));
    EXPECT_TRUE(Lowered::has(dump(*closure, lowered.env()), "early_set"));
}

TEST(LowerClosures, BlocksOnGenericExtendMethodsLower) {
    const Lowered lowered(
        "extend<T> slice<T> {\n"
        "    fn each<F: Fn(&T)>(&self, f: F) {\n"
        "        var i: usize = 0;\n"
        "        while i < self.length { f(&self[i]); i += 1; }\n"
        "    }\n"
        "}\n"
        "fn f(xs: slice<i32>) -> i32 { var n = 0; xs.each() { n = n + *it; }; return n; }"
    );
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "each::<"));
}

TEST(LowerClosures, ArrayReceiversAreViewedAsSlices) {
    const Lowered lowered(
        "extend<T> slice<T> { fn count(&self) -> usize { return self.length; } }\n"
        "fn f(a: i32[3]) -> usize { return a.count(); }"
    );
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "subslice"));
}

TEST(LowerClosures, FnOnceMoveBlocksConsumeTheirEnvironment) {
    const Lowered lowered(
        "@linear struct File { handle: i32; }\n"
        "fn dispose(file: File);\n"
        "fn run<F: Linear + FnOnce(i32) -> i32>(value: i32, f: F) -> i32 { return f(value); }\n"
        "fn f(file: File) { run(1) move { dispose(file); it }; }"
    );
    expect_valid(lowered);

    const std::string main_text = lowered.text("f");
    EXPECT_TRUE(Lowered::has(main_text, "closure#0 { move _"));
    EXPECT_TRUE(Lowered::has(main_text, "run::<F = closure#0>"));

    const Body* body = closure_body(lowered, 0);
    ASSERT_NE(body, nullptr);
    const std::string text = dump(*body, lowered.env());
    EXPECT_TRUE(Lowered::has(text, "_1: closure#0"));
    EXPECT_TRUE(Lowered::has(text, "move _1.0"));
    EXPECT_TRUE(Lowered::has(text, "mark_consumed(_1)"));
    EXPECT_TRUE(Lowered::has(text, "call dispose(move _"));
    EXPECT_FALSE(Lowered::has(text, "(*_1).0"));
}

TEST(LowerClosures, FnOnceCalleesAreMovedWhenCalled) {
    const Lowered lowered(
        "fn once<F: Linear + FnOnce(i32) -> i32>(x: i32, f: F) -> i32 { return f(x); }\n"
        "fn twice<F: Fn(i32) -> i32>(x: i32, f: F) -> i32 { return f(x); }"
    );
    expect_valid(lowered);

    EXPECT_TRUE(Lowered::has(lowered.text("once"), "call (move _2)(copy _1)"));
    EXPECT_TRUE(Lowered::has(lowered.text("twice"), "call (copy _2)(copy _1)"));
}

}
