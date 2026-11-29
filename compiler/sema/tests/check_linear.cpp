#include <gtest/gtest.h>

#include "check_fixture.hpp"
#include "types/adt/linear.hpp"

namespace mosaic::sema {

TEST(Linear, AttributeIsAcceptedOnStructsAndEnums) {
    expect_ok("@linear struct Handle { fd: i32; }");
    expect_ok("@linear enum Phase { Open(i32), Closed }");
}

TEST(Linear, AttributeIsRejectedOnFunctions) {
    expect_errors("@linear fn f() {}", {"E-TYPE-ATTR"});
}

TEST(Linear, AttributeTakesNoArguments) {
    expect_errors("@linear(1) struct Handle { fd: i32; }", {"E-TYPE-LINEAR"});
}

TEST(Linear, CannotBeCopy) {
    expect_errors("@linear @derive(Copy) struct Handle { fd: i32; }", {"E-TYPE-LINEAR"});
}

TEST(Linear, CannotDeclareDrop) {
    expect_errors("@linear struct Handle { fd: i32; fn drop(&mut self) {} }", {"E-TYPE-LINEAR"});
}

TEST(Linear, StructContainingALinearFieldCannotBeCopy) {
    expect_errors(
        "@linear struct Handle { fd: i32; }\n"
        "@derive(Copy) struct Session { handle: Handle; }",
        {"E-TYPE-LINEAR"}
    );
}

TEST(Linear, AffineStructsMayDeclareDrop) {
    expect_ok("struct Buffer { size: usize; fn drop(&mut self) {} }");
}

TEST(Linear, TypeParametersAreAffine) {
    expect_errors(
        "@linear struct Handle { fd: i32; }\n"
        "fn keep<T>(value: T) -> T { return value; }\n"
        "fn open() -> Handle;\n"
        "fn run() { let h = keep(open()); }",
        {"E-TYPE-LINEAR"}
    );
}

TEST(Linear, CopyBoundRejectsLinearArguments) {
    expect_errors(
        "@linear struct Handle { fd: i32; }\n"
        "fn keep<T: Copy>(value: T) -> T { return value; }\n"
        "fn open() -> Handle;\n"
        "fn run() { let h = keep(open()); }",
        {"E-TYPE-BOUND"}
    );
}

TEST(Linear, AffineArgumentsStayAccepted) {
    expect_ok(
        "struct Buffer { size: usize; }\n"
        "fn keep<T>(value: T) -> T { return value; }\n"
        "fn open() -> Buffer;\n"
        "fn run() { let b = keep(open()); }"
    );
}

TEST(Linear, ContainersOfLinearValuesAreLinear) {
    const Checked checked(
        "@linear struct Handle { fd: i32; }\n"
        "struct Session { handle: Handle; id: i32; }\n"
        "enum Slot { Empty, Full(Session) }\n"
        "struct Plain { id: i32; }\n"
        "fn make_handle() -> Handle;\n"
        "fn make_session() -> Session;\n"
        "fn make_slot() -> Slot;\n"
        "fn make_option() -> Option<Handle>;\n"
        "fn make_result() -> Result<Plain, Handle>;\n"
        "fn make_array() -> Handle[2];\n"
        "fn make_plain() -> Plain;\n"
        "fn make_plain_option() -> Option<Plain>;\n"
        "fn make_ints() -> i32[2];\n"
        "fn probe() {\n"
        "    let a = make_handle();\n"
        "    let b = make_session();\n"
        "    let c = make_slot();\n"
        "    let d = make_option();\n"
        "    let e = make_result();\n"
        "    let f = make_array();\n"
        "    let g = make_plain();\n"
        "    let h = make_plain_option();\n"
        "    let i = make_ints();\n"
        "}"
    );
    expect_ok(checked);

    const auto linear = [&](std::string_view name) {
        return is_linear_type(
            checked.typed,
            checked.typed.types,
            checked.typed.units[0].of(checked.binding(name))
        );
    };

    EXPECT_TRUE(linear("a"));
    EXPECT_TRUE(linear("b"));
    EXPECT_TRUE(linear("c"));
    EXPECT_TRUE(linear("d"));
    EXPECT_TRUE(linear("e"));
    EXPECT_TRUE(linear("f"));
    EXPECT_FALSE(linear("g"));
    EXPECT_FALSE(linear("h"));
    EXPECT_FALSE(linear("i"));
}

TEST(Linear, GenericContainersPropagateLinearArguments) {
    const Checked checked(
        "@linear struct Handle { fd: i32; }\n"
        "struct Box<T> { value: T; }\n"
        "struct Plain { id: i32; }\n"
        "fn make_a() -> Box<Handle>;\n"
        "fn make_b() -> Box<Plain>;\n"
        "fn make_c() -> Box<Box<Handle>>;\n"
        "fn probe() {\n"
        "    let a = make_a();\n"
        "    let b = make_b();\n"
        "    let c = make_c();\n"
        "}"
    );
    expect_ok(checked);

    const auto linear = [&](std::string_view name) {
        return is_linear_type(
            checked.typed,
            checked.typed.types,
            checked.typed.units[0].of(checked.binding(name))
        );
    };

    EXPECT_TRUE(linear("a"));
    EXPECT_FALSE(linear("b"));
    EXPECT_TRUE(linear("c"));
}

TEST(Linear, LinearBoundAcceptsLinearArguments) {
    expect_ok(
        "@linear struct Handle { fd: i32; }\n"
        "fn keep<T: Linear>(value: T) -> T { return value; }\n"
        "fn open() -> Handle;\n"
        "fn run() { let h = keep(open()); let Handle { fd } = h; }"
    );
}

TEST(Linear, LinearBoundAlsoAcceptsAffineArguments) {
    expect_ok(
        "struct Buffer { size: usize; }\n"
        "fn keep<T: Linear>(value: T) -> T { return value; }\n"
        "fn open() -> Buffer;\n"
        "fn run() { let b = keep(open()); }"
    );
}

TEST(Linear, LinearBoundCombinesWithOtherParameters) {
    expect_ok(
        "@linear struct Handle { fd: i32; }\n"
        "fn first<T: Linear, U: Copy>(value: T, other: U) -> T { return value; }\n"
        "fn open() -> Handle;\n"
        "fn run() { let h = first(open(), 3); let Handle { fd } = h; }"
    );
}

TEST(Linear, LinearParametersCannotFlowIntoAffineParameters) {
    expect_errors(
        "fn keep<T>(value: T) -> T { return value; }\n"
        "fn forward<T: Linear>(value: T) -> T { return keep(value); }",
        {"E-TYPE-LINEAR"}
    );
}

TEST(Linear, LinearParametersCanFlowIntoLinearParameters) {
    expect_ok(
        "fn keep<T: Linear>(value: T) -> T { return value; }\n"
        "fn forward<T: Linear>(value: T) -> T { return keep(value); }"
    );
}

TEST(Linear, ALinearParameterCannotAlsoBeCopy) {
    expect_errors("fn both<T: Linear + Copy>(value: T) -> T { return value; }", {"E-TYPE-BOUND"});
}

TEST(Linear, CopyBoundStillRejectsLinearParameters) {
    expect_errors(
        "fn needs_copy<T: Copy>(value: T) -> T { return value; }\n"
        "fn forward<T: Linear>(value: T) -> T { return needs_copy(value); }",
        {"E-TYPE-BOUND"}
    );
}

TEST(Linear, LinearParametersAreLinearInsideTheirBody) {
    const Checked checked(
        "struct Slot<T: Linear> { value: T; }\n"
        "fn probe<T: Linear, U>(first: T, second: U, slot: Slot<T>, option: Option<T>) {\n"
        "    let a = first;\n"
        "    let b = second;\n"
        "    let c = slot;\n"
        "    let d = option;\n"
        "}"
    );
    expect_ok(checked);

    const auto linear = [&](std::string_view name) {
        return is_linear_type(
            checked.typed,
            checked.typed.types,
            checked.typed.units[0].of(checked.binding(name))
        );
    };

    EXPECT_TRUE(linear("a"));
    EXPECT_FALSE(linear("b"));
    EXPECT_TRUE(linear("c"));
    EXPECT_TRUE(linear("d"));
}

TEST(Linear, GenericStructsWithALinearParameterFollowTheirArgument) {
    const Checked checked(
        "@linear struct Handle { fd: i32; }\n"
        "struct Plain { id: i32; }\n"
        "struct Slot<T: Linear> { value: T; }\n"
        "fn make_linear() -> Slot<Handle>;\n"
        "fn make_plain() -> Slot<Plain>;\n"
        "fn make_nested() -> Slot<Slot<Handle>>;\n"
        "fn probe() {\n"
        "    let a = make_linear();\n"
        "    let b = make_plain();\n"
        "    let c = make_nested();\n"
        "}"
    );
    expect_ok(checked);

    const auto linear = [&](std::string_view name) {
        return is_linear_type(
            checked.typed,
            checked.typed.types,
            checked.typed.units[0].of(checked.binding(name))
        );
    };

    EXPECT_TRUE(linear("a"));
    EXPECT_FALSE(linear("b"));
    EXPECT_TRUE(linear("c"));
}

TEST(Linear, ExtendBlocksCanDeclareTheLinearBound) {
    expect_ok(
        "@linear struct Handle { fd: i32; }\n"
        "struct Slot<T: Linear> { value: T; }\n"
        "extend<T: Linear> Slot<T> {\n"
        "    pub fn into_inner(self) -> T { let Slot { value } = self; return value; }\n"
        "}\n"
        "fn make() -> Slot<Handle>;\n"
        "fn run() { let h = make().into_inner(); let Handle { fd } = h; }"
    );
}

TEST(Linear, ExtendBlocksWithoutTheBoundRejectLinearArguments) {
    expect_errors(
        "@linear struct Handle { fd: i32; }\n"
        "struct Slot<T: Linear> { value: T; }\n"
        "extend<T> Slot<T> {\n"
        "    pub fn size(&self) -> i32 { return 1; }\n"
        "}\n"
        "fn make() -> Slot<Handle>;\n"
        "fn run() { let s = make(); let n = s.size(); let Slot { value } = s; "
        "let Handle { fd } = value; }",
        {"E-TYPE-LINEAR"}
    );
}

TEST(Linear, ResultUnwrapConsumesLinearArguments) {
    expect_ok(
        "@linear struct Handle { fd: i32; }\n"
        "extend<T: Linear, E> Result<T, E> {\n"
        "    pub fn unwrap(self) -> T {\n"
        "        return match self { Ok(value) => value, Err(_) => unreachable() };\n"
        "    }\n"
        "}\n"
        "fn open() -> Result<Handle, i32>;\n"
        "fn close(handle: Handle) { let Handle { fd } = handle; }\n"
        "fn run() { close(open().unwrap()); }"
    );
}

TEST(Linear, ResultUnwrapRejectsLinearErrors) {
    expect_errors(
        "@linear struct Handle { fd: i32; }\n"
        "extend<T: Linear, E> Result<T, E> {\n"
        "    pub fn unwrap(self) -> T {\n"
        "        return match self { Ok(value) => value, Err(_) => unreachable() };\n"
        "    }\n"
        "}\n"
        "fn make() -> Result<i32, Handle>;\n"
        "fn run() { let value = make().unwrap(); }",
        {"E-TYPE-LINEAR"}
    );
}

}
