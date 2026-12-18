#include <gtest/gtest.h>

#include <string>

#include "check_fixture.hpp"
#include "types/adt/detached.hpp"

namespace mosaic::sema {

namespace {

constexpr const char* send_decl = "fn send<T: Detached>(value: T) {}\n";

std::string send_program(std::string_view body) {
    return std::string(send_decl) + std::string(body);
}

}

TEST(Detached, OwnedValuesAreAccepted) {
    const Checked checked(send_program(
        "struct Point { x: i32; y: f64; }\n"
        "struct Box<T> { value: T; }\n"
        "enum Either<L, R> { Left(L), Right(R) }\n"
        "fn owned_string() -> string;\n"
        "fn run() {\n"
        "    send(1i32);\n"
        "    send(true);\n"
        "    send(owned_string());\n"
        "    send([1, 2, 3]);\n"
        "    send(Point { x: 1, y: 2.0 });\n"
        "    let either: Either<i32, bool> = Either.Left(3);\n"
        "    send(either);\n"
        "    let option: Option<i32> = Some(4);\n"
        "    send(option);\n"
        "    let result: Result<i32, bool> = Ok(5);\n"
        "    send(result);\n"
        "    let tuple: (i32, bool, Point) = (1, true, Point { x: 1, y: 2.0 });\n"
        "    send(tuple);\n"
        "    send(Box { value: Point { x: 3, y: 4.0 } });\n"
        "}"
    ));

    expect_ok(checked);
}

TEST(Detached, LinearContentsAreDetachedButNeedTheLinearBound) {
    const Checked checked(
        "@linear struct Ticket { id: i32; }\n"
        "struct Bag { ticket: Ticket; }\n"
        "fn forward<T: Linear + Detached>(value: T) -> T { return value; }\n"
        "fn issue() -> Ticket;\n"
        "fn run() { let ticket = forward(issue()); let Ticket { id } = ticket; print(id); }\n"
    );

    expect_ok(checked);
}

TEST(Detached, GenericWrappersPassThroughDetachedBounds) {
    const Checked checked(
        "struct Wrap<T: Detached> { value: T; }\n"
        "struct Pair<A: Detached, B: Detached> { first: A; second: B; }\n"
        "fn send<T: Detached>(value: T) {}\n"
        "fn pass<T: Detached>(value: T) { send(Wrap { value: value }); }\n"
        "fn pass_pair<A: Detached, B: Detached>(a: A, b: B) {\n"
        "    send(Pair { first: a, second: b });\n"
        "}\n"
        "fn pass_option<T: Detached>(value: Option<T>) { send(value); }\n"
        "fn pass_tuple<T: Detached>(a: T, b: i32) { send((a, b)); }\n"
    );

    expect_ok(checked);
}

TEST(Detached, UnboundedParametersAreNotDetached) {
    const Checked checked(send_program(
        "fn leak<T>(value: T) { send(value); }\n"
        "struct Box<T> { value: T; }\n"
        "fn leak_box<T>(value: Box<T>) { send(value); }\n"
    ));

    ASSERT_EQ(checked.codes(), errors({"E-TYPE-NOT-DETACHED", "E-TYPE-NOT-DETACHED"}));
    EXPECT_NE(checked.messages()[0].find("type parameter `T`"), std::string::npos);
    EXPECT_NE(checked.messages()[1].find("field 'value'"), std::string::npos);
    EXPECT_NE(checked.messages()[1].find("type parameter `T`"), std::string::npos);
}

TEST(Detached, BorrowsAreRejectedWithTheirFieldPath) {
    const Checked checked(send_program(
        "struct Source { size: i32; }\n"
        "struct Cursor { source: &Source; position: usize; }\n"
        "struct Inner { cursor: Cursor; }\n"
        "struct Outer { inner: Inner; pad: usize; }\n"
        "fn direct(source: &Source) { send(source); }\n"
        "fn exclusive(source: &mut Source) { send(source); }\n"
        "fn struct_value(cursor: Cursor) { send(cursor); }\n"
        "fn nested(outer: Outer) { send(outer); }\n"
        "fn enum_value(value: Option<&Source>) { send(value); }\n"
    ));

    ASSERT_EQ(
        checked.codes(),
        errors({
            "E-TYPE-NOT-DETACHED",
            "E-TYPE-NOT-DETACHED",
            "E-TYPE-NOT-DETACHED",
            "E-TYPE-NOT-DETACHED",
            "E-TYPE-NOT-DETACHED",
        })
    );
    EXPECT_NE(checked.messages()[0].find("borrow `&Source`"), std::string::npos);
    EXPECT_NE(checked.messages()[1].find("borrow `&mut Source`"), std::string::npos);
    EXPECT_NE(checked.messages()[2].find("field 'source'"), std::string::npos);
    EXPECT_NE(checked.messages()[2].find("&Source"), std::string::npos);
    EXPECT_NE(checked.messages()[3].find("field 'inner'"), std::string::npos);
    EXPECT_NE(checked.messages()[3].find("field 'cursor'"), std::string::npos);
    EXPECT_NE(checked.messages()[4].find("type argument 0"), std::string::npos);
}

TEST(Detached, ViewsRawPointersAndConfinedTypesAreRejected) {
    const Checked checked(send_program(
        "struct Source { size: i32; }\n"
        "struct Cursor { data: slice<u8>; }\n"
        "struct Text { text: string_view; }\n"
        "struct MutView { data: slice_mut<u8>; }\n"
        "struct RawPtr { pointer: raw<u8>; }\n"
        "@confined struct Handle<T> { index: usize; }\n"
        "@confined enum Token { Open, Closed }\n"
        "fn slice_value(c: Cursor) { send(c); }\n"
        "fn text_value(t: Text) { send(t); }\n"
        "fn mut_value(v: MutView) { send(v); }\n"
        "fn raw_value(r: RawPtr) { send(r); }\n"
        "fn handle_value(h: Handle<i32>) { send(h); }\n"
        "fn token_value(t: Token) { send(t); }\n"
    ));

    ASSERT_EQ(
        checked.codes(),
        errors({
            "E-TYPE-NOT-DETACHED",
            "E-TYPE-NOT-DETACHED",
            "E-TYPE-NOT-DETACHED",
            "E-TYPE-NOT-DETACHED",
            "E-TYPE-NOT-DETACHED",
            "E-TYPE-NOT-DETACHED",
        })
    );
    EXPECT_NE(checked.messages()[0].find("field 'data'"), std::string::npos);
    EXPECT_NE(checked.messages()[0].find("view `slice<u8>`"), std::string::npos);
    EXPECT_NE(checked.messages()[1].find("view `string_view`"), std::string::npos);
    EXPECT_NE(checked.messages()[2].find("view `slice_mut<u8>`"), std::string::npos);
    EXPECT_NE(checked.messages()[3].find("raw pointer `raw<u8>`"), std::string::npos);
    EXPECT_NE(checked.messages()[4].find("confined type `Handle<i32>`"), std::string::npos);
    EXPECT_NE(checked.messages()[5].find("confined type `Token`"), std::string::npos);
}

TEST(Detached, ConfinedNestedValuesNameTheFieldPath) {
    const Checked checked(send_program(
        "@confined struct Handle<T> { index: usize; }\n"
        "struct State { current: Option<Handle<i32>>; }\n"
        "fn state_value(state: State) { send(state); }\n"
    ));

    ASSERT_EQ(checked.codes(), errors({"E-TYPE-NOT-DETACHED"}));
    EXPECT_NE(checked.messages()[0].find("field 'current'"), std::string::npos);
    EXPECT_NE(checked.messages()[0].find("type argument 0"), std::string::npos);
    EXPECT_NE(checked.messages()[0].find("Handle<i32>"), std::string::npos);
}

TEST(Detached, RawHoldingContainersAreNotDetached) {
    const Checked checked(send_program(
        "struct RawBox<T> { pointer: raw<T>; length: usize; }\n"
        "fn raw_box(value: RawBox<i32>) { send(value); }\n"
    ));

    ASSERT_EQ(checked.codes(), errors({"E-TYPE-NOT-DETACHED"}));
    EXPECT_NE(checked.messages()[0].find("field 'pointer'"), std::string::npos);
    EXPECT_NE(checked.messages()[0].find("raw pointer `raw<T>`"), std::string::npos);
}

TEST(Detached, OwnedContainersFollowTheirElements) {
    const Checked checked(
        "struct OwnedVec<T> { items: T[2]; length: usize; }\n"
        "fn send<T: Detached>(value: T) {}\n"
        "fn ok(value: OwnedVec<i32>) { send(value); }\n"
        "fn bad(value: OwnedVec<&i32>) { send(value); }\n"
    );

    ASSERT_EQ(checked.codes(), errors({"E-TYPE-NOT-DETACHED"}));
    EXPECT_NE(checked.messages()[0].find("field 'items'"), std::string::npos);
    EXPECT_NE(checked.messages()[0].find("array element"), std::string::npos);
    EXPECT_NE(checked.messages()[0].find("borrow `&i32`"), std::string::npos);
}

TEST(Detached, StructLiteralsCheckGenericBounds) {
    const Checked checked(
        "struct Wrapper<T: Detached> { value: T; }\n"
        "struct Source { size: i32; }\n"
        "fn inferred(source: &Source) { let w = Wrapper { value: source }; }\n"
        "fn explicit(source: &Source) {\n"
        "    let w: Wrapper<&Source> = Wrapper { value: source };\n"
        "}\n"
    );

    ASSERT_EQ(checked.codes(), errors({"E-TYPE-NOT-DETACHED", "E-TYPE-NOT-DETACHED"}));
    EXPECT_NE(checked.messages()[0].find("borrow `&Source`"), std::string::npos);
    EXPECT_NE(checked.messages()[1].find("borrow `&Source`"), std::string::npos);
}

TEST(Detached, TypePathsCheckGenericBounds) {
    const Checked checked(
        "struct Wrapper<T: Detached> { value: T; }\n"
        "struct Source { size: i32; }\n"
        "fn make<T: Detached>() -> Wrapper<T>;\n"
        "fn good<T: Detached>(value: T) -> Wrapper<T>;\n"
        "fn bad(source: &Source) -> Wrapper<&Source>;\n"
        "fn unbounded<T>(value: T) -> Wrapper<T>;\n"
        "fn local(source: &Source) { var w: Wrapper<&Source>; }\n"
        "struct Holder { field: Wrapper<&Source>; }\n"
        "fn mixed(source: &Source) {\n"
        "    let w: Wrapper<&Source> = Wrapper { value: source };\n"
        "}\n"
    );

    ASSERT_EQ(
        checked.codes(),
        errors({
            "E-TYPE-NOT-DETACHED",
            "E-TYPE-NOT-DETACHED",
            "E-TYPE-NOT-DETACHED",
            "E-TYPE-NOT-DETACHED",
            "E-TYPE-NOT-DETACHED",
        })
    );
    EXPECT_NE(checked.messages()[0].find("borrow `&Source`"), std::string::npos);
    EXPECT_NE(checked.messages()[1].find("type parameter `T`"), std::string::npos);
    EXPECT_NE(checked.messages()[2].find("borrow `&Source`"), std::string::npos);
    EXPECT_NE(checked.messages()[3].find("borrow `&Source`"), std::string::npos);
    EXPECT_NE(checked.messages()[4].find("borrow `&Source`"), std::string::npos);
}

TEST(Detached, ClosuresFollowTheirCaptures) {
    const Checked checked(
        "struct Source { size: i32; }\n"
        "fn send_once<F: Detached + FnOnce(i32) -> i32>(f: F) -> i32;\n"
        "fn moved() -> i32 {\n"
        "    let n = 2;\n"
        "    return send_once() move { it + n };\n"
        "}\n"
        "fn borrowed() -> i32 {\n"
        "    let n = 2;\n"
        "    return send_once() { it + n };\n"
        "}\n"
        "fn borrowed_source(source: &Source) -> i32 {\n"
        "    return send_once() move { it + source.size };\n"
        "}\n"
    );

    ASSERT_EQ(checked.codes(), errors({"E-TYPE-NOT-DETACHED", "E-TYPE-NOT-DETACHED"}));
    EXPECT_NE(checked.messages()[0].find("capture 'n'"), std::string::npos);
    EXPECT_NE(checked.messages()[1].find("capture 'source'"), std::string::npos);
    EXPECT_NE(checked.messages()[1].find("&Source"), std::string::npos);
}

TEST(Detached, ConfinedAttributeSyntaxAndConformance) {
    expect_ok("@confined struct Handle { index: usize; }");
    expect_ok("@confined enum State { Open, Closed }");
    expect_errors("@confined fn f() {}", {"E-TYPE-ATTR"});
    expect_errors("@confined(1) struct Handle { index: usize; }", {"E-TYPE-ATTR"});
    expect_errors("@unknown struct Handle { index: usize; }", {"E-TYPE-ATTR"});
    expect_errors("struct Fake : Detached { index: usize; }", {"E-TYPE-NOT-DETACHED"});
    expect_errors(
        "struct Fake { index: usize; }\nextend Fake : Detached {}",
        {"E-TYPE-NOT-DETACHED"}
    );
}

TEST(Detached, CyclicAdtsAreHandled) {
    const Checked checked(
        "struct Node { next: Option<Node>; }\n"
        "struct Wrapper { node: Node; }\n"
        "struct BadNode { next: Option<BadNode>; source: &i32; }\n"
        "fn send<T: Detached>(value: T) {}\n"
        "fn ok(node: Node) { send(node); }\n"
        "fn nested(node: Wrapper) { send(node); }\n"
        "fn bad(node: BadNode) { send(node); }\n"
    );

    ASSERT_EQ(checked.codes(), errors({"E-TYPE-NOT-DETACHED"}));
    EXPECT_NE(checked.messages()[0].find("field 'source'"), std::string::npos);
}

}
