#include <gtest/gtest.h>

#include "check_fixture.hpp"

namespace mosaic::sema {

TEST(Tuples, LiteralsTypesAndFieldsAgree) {
    expect_ok(
        "fn swap(pair: (i32, i64)) -> (i64, i32) { let (a, b) = pair; return (b, a); }"
        "fn first(pair: (i32, i64)) -> i32 { return pair.0; }"
        "fn nested(value: ((i32, i32), bool)) -> i32 { return value.0.1; }"
    );
}

TEST(Tuples, ElementTypesAreChecked) {
    const Checked checked("fn f() -> (i32, bool) { return (1, 2); }");

    EXPECT_EQ(checked.codes(), errors({"E-TYPE-MISMATCH"}));
}

TEST(Tuples, PatternArityIsChecked) {
    const Checked checked("fn f(pair: (i32, i32)) -> i32 { let (a, b, c) = pair; return a; }");

    EXPECT_EQ(checked.codes(), errors({"E-TYPE-MISMATCH"}));
}

TEST(Tuples, UnknownFieldIsReported) {
    const Checked checked("fn f(pair: (i32, i32)) -> i32 { return pair.2; }");

    EXPECT_EQ(checked.codes(), errors({"E-TYPE-UNKNOWN-FIELD"}));
}

TEST(Tuples, MatchingOnTuplesChecksExhaustiveness) {
    expect_ok(
        "fn f(pair: (bool, bool)) -> i32 {"
        " return match pair { (true, _) => 1, (false, true) => 2, (false, false) => 3 }; }"
    );

    const Checked checked(
        "fn f(pair: (bool, bool)) -> i32 { return match pair { (true, _) => 1 }; }"
    );
    EXPECT_EQ(checked.codes(), errors({"E-TYPE-NONEXHAUSTIVE"}));
}

}
