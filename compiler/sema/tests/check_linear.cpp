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

}
