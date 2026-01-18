#include <gtest/gtest.h>

#include "check_fixture.hpp"

namespace mosaic::sema {

TEST(Indexing, ArrayElementTypes) {
    const Checked checked(
        "fn f(a: u8[4], s: slice<i16>, m: slice_mut<f32>) { let x = a[1]; let y = s[0]; let z = "
        "m[2]; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "u8");
    EXPECT_EQ(checked.binding_type("y"), "i16");
    EXPECT_EQ(checked.binding_type("z"), "f32");
}

TEST(Indexing, ConstantIndexOutOfRange) {
    expect_errors("fn f(a: u8[4]) { let x = a[4]; }", {"E-TYPE-INDEX-RANGE"});
    expect_errors("fn f(a: u8[4]) { let x = a[100]; }", {"E-TYPE-INDEX-RANGE"});
    expect_ok("fn f(a: u8[4]) { let x = a[3]; }");
}

TEST(Indexing, ConstantIndexThroughConst) {
    expect_errors("const I: usize = 7;\nfn f(a: u8[4]) { let x = a[I]; }", {"E-TYPE-INDEX-RANGE"});
    expect_ok("const I: usize = 2;\nfn f(a: u8[4]) { let x = a[I]; }");
}

TEST(Indexing, ConstantIndexArithmetic) {
    expect_errors("fn f(a: u8[4]) { let x = a[2 + 2]; }", {"E-TYPE-INDEX-RANGE"});
    expect_ok("fn f(a: u8[4]) { let x = a[1 + 2]; }");
}

TEST(Indexing, OutOfRangeThroughReference) {
    expect_errors("fn f(a: &u8[4]) { let x = a[9]; }", {"E-TYPE-INDEX-RANGE"});
}

TEST(Indexing, DynamicIndicesAreNotRangeChecked) {
    expect_ok("fn f(a: u8[4], i: usize) { let x = a[i]; }");
    expect_ok("fn f(s: slice<u8>) { let x = s[1000]; }");
}

TEST(Indexing, IndexMustBeUsize) {
    expect_errors("fn f(a: u8[4], i: i32) { let x = a[i]; }", {"E-TYPE-MISMATCH"});
    expect_errors("fn f(a: u8[4]) { let x = a[true]; }", {"E-TYPE-MISMATCH"});
    expect_errors("fn f(a: u8[4], i: u8) { let x = a[i]; }", {"E-TYPE-MISMATCH"});
}

TEST(Indexing, LiteralIndexTakesUsize) {
    const Checked checked("fn f(a: u8[4]) { let x = a[1]; }");

    expect_ok(checked);
}

TEST(Indexing, CannotIndexScalars) {
    expect_errors("fn f(a: i32) { let x = a[0]; }", {"E-TYPE-INDEX"});
    expect_errors("fn f(a: bool) { let x = a[0]; }", {"E-TYPE-INDEX"});
}

TEST(Indexing, StringsIndexAsBytes) {
    const Checked checked("fn f(a: string_view) { let x = a[0]; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "u8");
}

TEST(Indexing, StringBytesAreReadOnly) {
    expect_errors("fn f(a: string_view) { a[0] = 1; }", {"E-TYPE-MUTABILITY"});
}

TEST(Indexing, UserTypesCannotBeIndexed) {
    expect_errors("struct S { n: u8; }\nfn f(s: S) { let x = s[0]; }", {"E-TYPE-INDEX"});
}

TEST(Indexing, OpaqueContainersAreSilent) {
    expect_ok("fn f(v: Vec<u8>, m: Map<u8, u8>) { let a = v[0]; let b = m[1]; }");
}

TEST(Indexing, AssignmentThroughIndex) {
    expect_ok("fn f() { var a = [1, 2, 3]; a[0] = 5; }");
    expect_errors("fn f() { let a = [1, 2, 3]; a[0] = 5; }", {"E-TYPE-MUTABILITY"});
    expect_errors("fn f(s: slice<u8>) { s[0] = 1; }", {"E-TYPE-MUTABILITY"});
    expect_ok("fn f(s: slice_mut<u8>) { s[0] = 1; }");
    expect_errors("fn f(a: &u8[3]) { a[0] = 1; }", {"E-TYPE-MUTABILITY"});
    expect_ok("fn f(a: &mut u8[3]) { a[0] = 1; }");
}

TEST(Indexing, AssignmentTypeThroughIndex) {
    expect_errors("fn f(s: slice_mut<u8>) { s[0] = true; }", {"E-TYPE-MISMATCH"});
}

TEST(Slicing, ProducesSlices) {
    const Checked checked(
        "fn f(a: u8[8], s: slice<u8>) { let x = a[1:3]; let y = a[:]; let z = s[2:]; let w = "
        "a[:4]; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "slice<u8>");
    EXPECT_EQ(checked.binding_type("y"), "slice<u8>");
    EXPECT_EQ(checked.binding_type("z"), "slice<u8>");
    EXPECT_EQ(checked.binding_type("w"), "slice<u8>");
}

TEST(Slicing, ExclusiveBorrowsProduceMutableSlices) {
    const Checked checked(
        "fn f(a: &mut u8[8], m: slice_mut<u8>) { let x = a[1:3]; let y = m[:]; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "slice_mut<u8>");
    EXPECT_EQ(checked.binding_type("y"), "slice_mut<u8>");
}

TEST(Slicing, ConstantBoundsAreChecked) {
    expect_errors("fn f(a: u8[4]) { let x = a[0:5]; }", {"E-TYPE-INDEX-RANGE"});
    expect_errors("fn f(a: u8[4]) { let x = a[:9]; }", {"E-TYPE-INDEX-RANGE"});
    expect_errors("fn f(a: u8[4]) { let x = a[9:]; }", {"E-TYPE-INDEX-RANGE"});
    expect_errors("fn f(a: u8[4]) { let x = a[3:1]; }", {"E-TYPE-INDEX-RANGE"});
    expect_ok("fn f(a: u8[4]) { let x = a[0:4]; let y = a[4:]; let z = a[2:2]; }");
}

TEST(Slicing, BoundsMustBeUsize) {
    expect_errors("fn f(a: u8[4], i: i32) { let x = a[0:i]; }", {"E-TYPE-MISMATCH"});
}

TEST(Slicing, StringViewsSliceToStringViews) {
    const Checked checked("fn f(s: string_view) { let x = s[1:]; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "string_view");
}

TEST(Slicing, ScalarsCannotBeSliced) {
    expect_errors("fn f(a: i32) { let x = a[0:1]; }", {"E-TYPE-INDEX"});
}

TEST(Slicing, SlicesFeedSliceParameters) {
    expect_ok("fn sum(s: slice<u8>) {}\nfn f(a: u8[8]) { sum(a[2:6]); }");
}

TEST(Slicing, ElementAddresses) {
    const Checked checked("fn f(s: slice<u8>) { let r = &s[0]; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("r"), "&u8");
}

}
