#include <gtest/gtest.h>

#include "check_fixture.hpp"

namespace mosaic::sema {

TEST(Bytes, ByteViewIsABuiltinType) {
    const Checked checked("fn f(b: byte_view) { let n = b.len(); let x = b[0]; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("n"), "usize");
    EXPECT_EQ(checked.binding_type("x"), "u8");
}

TEST(Bytes, IndexingYieldsU8) {
    const Checked checked("fn f(b: byte_view, i: usize) { let x = b[i]; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "u8");
}

TEST(Bytes, SlicingYieldsByteView) {
    const Checked checked("fn f(b: byte_view) { let x = b[1:3]; let y = b[1:]; let z = b[:]; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "byte_view");
    EXPECT_EQ(checked.binding_type("y"), "byte_view");
    EXPECT_EQ(checked.binding_type("z"), "byte_view");
}

TEST(Bytes, EqualityAndOrderingUseRawBytes) {
    expect_ok("fn f(a: byte_view, b: byte_view) { let same = a == b; let less = a < b; }");
}

TEST(Bytes, RejectsImplicitConversion) {
    expect_errors("fn f(b: byte_view) { let s: string_view = b; }", {"E-TYPE-MISMATCH"});
    expect_errors("fn f(s: string_view) { let b: byte_view = s; }", {"E-TYPE-MISMATCH"});
    expect_errors(
        "fn take(s: string_view) {}\nfn f(b: byte_view) { take(b); }",
        {"E-TYPE-MISMATCH"}
    );
    expect_errors(
        "fn take(b: byte_view) {}\nfn f(s: string_view) { take(s); }",
        {"E-TYPE-MISMATCH"}
    );
}

TEST(Bytes, AllowsExplicitCasts) {
    const Checked checked(
        "fn f(b: byte_view, s: string_view) {\n"
        "    let x = unsafe { b as string_view };\n"
        "    let y = s as byte_view;\n"
        "}\n"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "string_view");
    EXPECT_EQ(checked.binding_type("y"), "byte_view");
}

TEST(Bytes, RequiresUnsafeForUncheckedText) {
    expect_errors("fn f(b: byte_view) { let x = b as string_view; }", {"E-TYPE-UNSAFE"});
}

TEST(Bytes, ViewPartsConstructorsRequireUnsafe) {
    expect_errors("fn f(p: raw<u8>) { let s = string_view_from_parts(p, 1); }", {"E-TYPE-UNSAFE"});
    expect_errors("fn f(p: raw<u8>) { let b = byte_view_from_parts(p, 1); }", {"E-TYPE-UNSAFE"});
}

TEST(Bytes, ViewPartsConstructorsBuildViews) {
    const Checked checked(
        "fn f(p: raw<u8>) {\n"
        "    let s = unsafe { string_view_from_parts(p, 3) };\n"
        "    let b = unsafe { byte_view_from_parts(p, 3) };\n"
        "}\n"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("s"), "string_view");
    EXPECT_EQ(checked.binding_type("b"), "byte_view");
}

TEST(Bytes, ViewPartsConstructorsCheckArgumentTypes) {
    expect_errors(
        "fn f(p: raw<u16>) { let s = unsafe { string_view_from_parts(p, 1) }; }",
        {"E-TYPE-MISMATCH"}
    );
    expect_errors(
        "fn f(p: raw<u8>, n: i32) { let s = unsafe { string_view_from_parts(p, n) }; }",
        {"E-TYPE-MISMATCH"}
    );
    expect_errors(
        "fn f(p: raw<u8>) { let b = unsafe { byte_view_from_parts(p, 1, 2) }; }",
        {"E-TYPE-ARITY"}
    );
}

TEST(Bytes, CannotBePrintedAsText) {
    expect_errors("fn f(b: byte_view) { print(b); }", {"E-TYPE-MISMATCH"});
}

}
