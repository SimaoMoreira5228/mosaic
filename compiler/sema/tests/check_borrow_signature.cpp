#include <gtest/gtest.h>

#include "check_fixture.hpp"

namespace mosaic::sema {

TEST(BorrowSignature, ViewFromTwoBorrowedParametersIsAmbiguous) {
    expect_errors("fn pick(a: &i32, b: &i32) -> &i32 { return a; }", {"E-TYPE-AMBIGUOUS-BORROW"});
    expect_errors(
        "fn pick(a: string_view, b: slice<u8>) -> Option<string_view> { return Some(a); }",
        {"E-TYPE-AMBIGUOUS-BORROW"}
    );
}

TEST(BorrowSignature, SingleBorrowedParameterIsTheOrigin) {
    expect_ok("fn pick(a: &i32, b: i32) -> &i32 { return a; }");
}

TEST(BorrowSignature, SelfIsTheDesignatedOrigin) {
    expect_ok(
        "struct S { x: i32; }\n"
        "extend S { fn pick(&self, other: &i32) -> &i32 { return &self.x; } }"
    );
}

TEST(BorrowSignature, AggregatesMayHoldSeveralViews) {
    expect_ok(
        "struct Pair { a: &i32; b: &i32; }\n"
        "fn make(a: &i32, b: &i32) -> Pair { return Pair { a: a, b: b }; }"
    );
}

}
