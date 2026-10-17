#include <gtest/gtest.h>

#include "check_fixture.hpp"

namespace mosaic::sema {

namespace {

constexpr std::string_view prelude =
    "interface Allocator { fn grab(&mut self) -> i32; }\n"
    "@arena struct Region { used: i32; }\n"
    "extend Region : Allocator { fn grab(&mut self) -> i32 { return self.used; } }\n"
    "struct Heap { used: i32; }\n"
    "extend Heap : Allocator { fn grab(&mut self) -> i32 { return self.used; } }\n"
    "struct Holder<T, A: Allocator> { value: T; allocator: A; }\n"
    "extend<T, A: Allocator> Holder<T, A> {\n"
    "    static fn new_in(value: T, allocator: A) -> Holder<T, A> {\n"
    "        return Holder { value: value, allocator: allocator };\n"
    "    }\n"
    "}\n"
    "struct Token { id: i32; fn drop(&mut self) {} }\n"
    "@derive(Copy) struct Plain { id: i32; }\n"
    "struct Boxed { token: Token; }\n"
    "@derive(Copy) struct Pair<T> { first: T; second: T; }\n";

std::string program(std::string_view body) {
    return std::string(prelude) + std::string(body);
}

}

TEST(Arena, AttributeIsAcceptedOnStructs) {
    expect_ok("@arena struct Region { used: i32; }");
}

TEST(Arena, AttributeIsRejectedOnFunctions) {
    expect_errors("@arena fn f() {}", {"E-TYPE-ATTR"});
}

TEST(Arena, AttributeTakesNoArguments) {
    expect_errors("@arena(1) struct Region { used: i32; }", {"E-TYPE-ARENA"});
}

TEST(Arena, CopyValuesMayLiveInAnArena) {
    expect_ok(program(
        "fn run() {\n"
        "    let a = Holder.new_in(1, Region { used: 0 });\n"
        "    let b = Holder.new_in(Plain { id: 2 }, Region { used: 0 });\n"
        "    let c = Holder.new_in(Pair { first: 1, second: 2 }, Region { used: 0 });\n"
        "}"
    ));
}

TEST(Arena, DropTypesAreRejected) {
    expect_errors(
        program("fn run() { let a = Holder.new_in(Token { id: 1 }, Region { used: 0 }); }"),
        {"E-TYPE-ARENA"}
    );
}

TEST(Arena, StructLiteralsRejectDropTypes) {
    expect_errors(
        program(
            "fn run() { let a: Holder<Token, Region> = Holder { "
            "value: Token { id: 1 }, allocator: Region { used: 0 } }; }"
        ),
        {"E-TYPE-ARENA"}
    );
}

TEST(Arena, InferredStructLiteralsRejectDropTypes) {
    expect_errors(
        program(
            "fn run() { let a = Holder { "
            "value: Token { id: 1 }, allocator: Region { used: 0 } }; }"
        ),
        {"E-TYPE-ARENA"}
    );
}

TEST(Arena, StructLiteralsAcceptCopyValuesAndOrdinaryAllocators) {
    expect_ok(program(
        "fn run() { "
        "let a = Holder { value: Plain { id: 1 }, allocator: Region { used: 0 } }; "
        "let b = Holder { value: Token { id: 2 }, allocator: Heap { used: 0 } }; }"
    ));
}

TEST(Arena, EnumRecordLiteralsRejectDropTypes) {
    expect_errors(
        program(
            "enum Wrapped<T, A: Allocator> { Value { item: T, allocator: A } }\n"
            "fn run() { let a = Wrapped.Value { "
            "item: Token { id: 1 }, allocator: Region { used: 0 } }; }"
        ),
        {"E-TYPE-ARENA"}
    );
}

TEST(Arena, TypesContainingDropTypesAreRejected) {
    expect_errors(
        program(
            "fn run() { let a = Holder.new_in(Boxed { token: Token { id: 1 } }, "
            "Region { used: 0 }); }"
        ),
        {"E-TYPE-ARENA"}
    );
}

TEST(Arena, GenericArgumentsAreChecked) {
    expect_errors(
        program(
            "fn run() { let a = Holder.new_in(Pair { first: Token { id: 1 }, "
            "second: Token { id: 2 } }, Region { used: 0 }); }"
        ),
        {"E-TYPE-ARENA"}
    );
}

TEST(Arena, UnboundedTypeParametersAreRejected) {
    expect_errors(
        program("fn run<T>(value: T) { let a = Holder.new_in(value, Region { used: 0 }); }"),
        {"E-TYPE-ARENA"}
    );
}

TEST(Arena, CopyBoundedTypeParametersAreAccepted) {
    expect_ok(
        program("fn run<T: Copy>(value: T) { let a = Holder.new_in(value, Region { used: 0 }); }")
    );
}

TEST(Arena, OrdinaryAllocatorsAcceptAnyValue) {
    expect_ok(program("fn run() { let a = Holder.new_in(Token { id: 1 }, Heap { used: 0 }); }"));
}

}
