#include <gtest/gtest.h>

#include <string>

#include "check_fixture.hpp"

namespace mosaic::sema {

namespace {

const char* twice_with_local = R"(
const fn twice(x: usize) -> usize {
    let y = x * 2;
    return y;
}
)";

}

TEST(ConstEval, ConstItemCallsFunctionWithLocal) {
    const Checked checked(
        std::string(twice_with_local) +
        "const N: usize = twice(2);\nfn f() { let a: u8[N] = [1, 2, 3, 4]; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a"), "u8[4]");
}

TEST(ConstEval, ArrayLengthCallsConstFunction) {
    const Checked checked(
        "const fn twice(x: i32) -> i32 { x * 2 }\n"
        "fn f() { let a: i32[twice(2)] = [1, 2, 3, 4]; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a"), "i32[4]");
}

TEST(ConstEval, NestedConstFunctionCalls) {
    const Checked checked(
        "const fn inc(x: i32) -> i32 { return x + 1; }\n"
        "const fn twice_inc(x: i32) -> i32 { let y = inc(x); return inc(y); }\n"
        "fn f() { let a: i32[twice_inc(2)] = [1, 2, 3, 4]; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a"), "i32[4]");
}

TEST(ConstEval, StaticConstFunctionCalls) {
    const Checked checked(
        "struct Math { static const fn twice(x: usize) -> usize { return x * 2; } }\n"
        "const N: usize = Math.twice(2);\n"
        "fn f() { let a: u8[N] = [1, 2, 3, 4]; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a"), "u8[4]");
}

TEST(ConstEval, QualifiedFreeFunctionCallsAcrossUnits) {
    const Checked checked({
        Source{
            .path = "math.mos",
            .text = "module math;\n"
                    "pub const fn twice(x: usize) -> usize { return x * 2; }\n",
        },
        Source{
            .path = "main.mos",
            .text = "module main;\n"
                    "import math;\n"
                    "const N: usize = math.twice(2);\n"
                    "fn f() { let a: u8[N] = [1, 2, 3, 4]; }\n",
        },
    });

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a", 0, 1), "u8[4]");
}

TEST(ConstEval, ArrayRepeatCountUsesConstEvaluator) {
    const Checked checked(
        "const fn twice(x: usize) -> usize { return x * 2; }\n"
        "fn f() { let a = [7u8; twice(2)]; let b = [1u8; 3 + 2]; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a"), "u8[4]");
    EXPECT_EQ(checked.binding_type("b"), "u8[5]");
}

TEST(ConstEval, ArrayRepeatCountMustBeConstant) {
    expect_errors("fn f() { var n: usize = 2; let a = [1u8; n]; }", {"E-TYPE-ARRAY-LENGTH"});
}

TEST(ConstEval, NonConstFunctionIsNotEvaluated) {
    expect_errors(
        "fn twice(x: usize) -> usize { return x * 2; }\n"
        "fn f() { var a: u8[twice(2)]; }",
        {"E-TYPE-ARRAY-LENGTH"}
    );
}

TEST(ConstEval, RecursionIsRejected) {
    expect_errors(
        "const fn forever_(x: usize) -> usize { return forever_(x); }\n"
        "fn f() { var a: u8[forever_(1)]; }",
        {"E-TYPE-ARRAY-LENGTH"}
    );
}

TEST(ConstEval, WrongArgumentCountStillFailsTypeChecking) {
    expect_errors(
        std::string(twice_with_local) + "const N: usize = twice(1, 2);",
        {"E-TYPE-ARITY"}
    );
}

TEST(ConstEval, WrongArgumentTypeStillFailsTypeChecking) {
    expect_errors(
        std::string(twice_with_local) + "const N: usize = twice(true);",
        {"E-TYPE-MISMATCH"}
    );
}

}
