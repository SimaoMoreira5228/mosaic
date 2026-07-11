#include <gtest/gtest.h>

#include "check_fixture.hpp"

namespace mosaic::sema {

TEST(CString, FromRawRequiresUnsafe) {
    expect_errors("fn f(p: raw<c_char>) { let s = c_string_view_from_raw(p); }", {"E-TYPE-UNSAFE"});
}

TEST(CString, FromRawBuildsACStringView) {
    const Checked checked("fn f(p: raw<c_char>) { let s = unsafe { c_string_view_from_raw(p) }; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("s"), "c_string_view");
}

TEST(CString, FromRawChecksThePointerType) {
    expect_errors(
        "fn f(p: raw<u8>) { let s = unsafe { c_string_view_from_raw(p) }; }",
        {"E-TYPE-MISMATCH"}
    );
    expect_errors(
        "fn f(p: raw<c_int>) { let s = unsafe { c_string_view_from_raw(p) }; }",
        {"E-TYPE-MISMATCH"}
    );
}

TEST(CString, FromRawChecksArity) {
    expect_errors(
        "fn f(p: raw<c_char>) { let s = unsafe { c_string_view_from_raw(p, 1) }; }",
        {"E-TYPE-ARITY"}
    );
}

TEST(CString, AsRawReturnsRawCChar) {
    const Checked checked("fn f(v: c_string_view) { let p = c_string_view_as_raw(v); }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("p"), "raw<c_char>");
}

TEST(CString, AsRawIsSafe) {
    const Checked checked("fn f(v: c_string_view) { let p = c_string_view_as_raw(v); }");

    expect_ok(checked);
}

TEST(CString, AsRawChecksTheViewType) {
    expect_errors("fn f(v: string_view) { let p = c_string_view_as_raw(v); }", {"E-TYPE-MISMATCH"});
}

}
