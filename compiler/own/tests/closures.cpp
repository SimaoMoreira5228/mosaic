#include <gtest/gtest.h>

#include <string>

#include "own_fixture.hpp"

namespace mosaic::own {

namespace {

constexpr std::string_view apply_decl = "fn apply<F: Fn(i32) -> i32>(x: i32, f: F) -> i32;\n";
constexpr std::string_view both_decl = "fn both<F: Fn(i32) -> i32>(b: &mut Buffer, f: F);\n";

std::string with_apply(std::string_view body) {
    return std::string(apply_decl) + std::string(body);
}

std::vector<std::string> all_codes(const Program& program) {
    std::vector<std::string> result;
    for (const mir::Body& body : program.mir.bodies) {
        if (body.kind != mir::BodyKind::Closure) {
            continue;
        }

        base::Diagnostics diagnostics;
        Analyzer analyzer(program.env(), diagnostics);
        static_cast<void>(analyzer.run(body));
        for (const base::Diagnostic& diagnostic : diagnostics.all()) {
            result.emplace_back(diagnostic.code);
        }
    }
    return result;
}

}

TEST(OwnershipClosures, SharedBorrowsEndWithTheCall) {
    const Program program(with_apply(
        "fn f() { var b = Buffer.allocate(1); apply(1) { b.read() as i32 }; b.write(\"x\"); }"
    ));
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("f").empty());
}

TEST(OwnershipClosures, MutableCapturesEndWithTheCall) {
    const Program program(
        with_apply("fn f() { var b = Buffer.allocate(1); apply(1) { b.grow(2); it }; b.read(); }")
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("f").empty());
}

TEST(OwnershipClosures, CopyCapturesStayUsableAfterMove) {
    const Program program(
        with_apply("fn f(n: i32) -> i32 { let r = apply(1) move { it + n }; return r + n; }")
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("f").empty());
}

TEST(OwnershipClosures, MoveCaptureMovesTheValue) {
    const Program program(with_apply(
        "fn f() { var b = Buffer.allocate(1); apply(1) move { b.read() as i32 }; b.read(); }"
    ));
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("f"), "E-MOVE-USE"));
}

TEST(OwnershipClosures, MovedValueCannotBeMovedAgain) {
    const Program program(with_apply(
        "fn f() { var b = Buffer.allocate(1); apply(1) move { b.read() as i32 }; consume(b); }"
    ));
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("f"), "E-MOVE-USE"));
}

TEST(OwnershipClosures, ClosureKeepsItsBorrowAliveDuringTheCall) {
    const Program program(
        std::string(both_decl) +
        "fn f() { var b = Buffer.allocate(1); both(&mut b) { b.read() as i32 }; }"
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("f"), "E-BORROW-CONFLICT"));
}

TEST(OwnershipClosures, MutableCaptureConflictsWithALiveBorrow) {
    const Program program(with_apply(
        "fn f() { var b = Buffer.allocate(1); let r = &b; apply(1) { b.grow(2); it }; r.read(); }"
    ));
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("f"), "E-BORROW-CONFLICT"));
}

TEST(OwnershipClosures, SharedCaptureConflictsWithALiveMutableBorrow) {
    const Program program(with_apply(
        "fn f() { var b = Buffer.allocate(1); let w = &mut b; apply(1) { b.read() as i32 }; "
        "w.grow(1); }"
    ));
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(program.codes("f"), "E-BORROW-CONFLICT"));
}

TEST(OwnershipClosures, SharedCapturesCoexist) {
    const Program program(with_apply(
        "fn f() { var b = Buffer.allocate(1); let r = &b; apply(1) { b.read() as i32 }; r.read(); }"
    ));
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("f").empty());
}

TEST(OwnershipClosures, BlocksCannotMoveOutOfBorrowedCaptures) {
    const Program program(
        with_apply("fn f() { var b = Buffer.allocate(1); apply(1) { consume(b); it }; }")
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(program.codes("f").empty());
    EXPECT_TRUE(has_code(all_codes(program), "E-MOVE-OUT-BORROW"));
}

TEST(OwnershipClosures, MoveBlocksCannotRelinquishTheirEnvironment) {
    const Program program(
        with_apply("fn f() { var b = Buffer.allocate(1); apply(1) move { consume(b); it }; }")
    );
    ASSERT_TRUE(program.ready);
    EXPECT_TRUE(has_code(all_codes(program), "E-MOVE-OUT-BORROW"));
}

TEST(OwnershipClosures, ValidatorAgreesWithClosureBodies) {
    const Program program(with_apply(
        "fn f(n: i32) -> i32 { var b = Buffer.allocate(1); return apply(n) { b.grow(1); it + n }; }"
    ));
    ASSERT_TRUE(program.ready);

    base::Diagnostics diagnostics;
    const mir::Env env = program.env();
    const Outcome outcome = check(program.mir, env, diagnostics, Options{.validate = true});
    EXPECT_EQ(outcome.invalid, 0U);
    EXPECT_EQ(outcome.rejected, 0U);
}

}
