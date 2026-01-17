#include <gtest/gtest.h>

#include "check_fixture.hpp"

namespace mosaic::sema {

namespace {

constexpr const char* units = "distinct type Meters = f64;\n"
                              "distinct type Feet = f64;\n"
                              "distinct type UserId = u32;\n";

std::string with_units(const char* body) {
    return std::string(units) + body;
}

}

TEST(Distinct, ValuesAreBuiltWithExplicitCasts) {
    const Checked checked(with_units(
        "fn f() { let m: Meters = 1.5 as Meters; let raw = m as f64; let id = 7 as UserId; }"
    ));

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("m"), "Meters");
    EXPECT_EQ(checked.binding_type("raw"), "f64");
    EXPECT_EQ(checked.binding_type("id"), "UserId");
}

TEST(Distinct, OperatorsFollowTheUnderlyingType) {
    const Checked checked(with_units(
        "fn f(a: Meters, b: Meters, i: UserId) {\n"
        "    let sum = a + b;\n"
        "    let less = a < b;\n"
        "    let same = a == b;\n"
        "    let flipped = -a;\n"
        "    let bits = ~i;\n"
        "    let shifted = i << 2;\n"
        "}"
    ));

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("sum"), "Meters");
    EXPECT_EQ(checked.binding_type("less"), "bool");
    EXPECT_EQ(checked.binding_type("flipped"), "Meters");
    EXPECT_EQ(checked.binding_type("bits"), "UserId");
    EXPECT_EQ(checked.binding_type("shifted"), "UserId");
}

TEST(Distinct, CompoundAssignmentKeepsTheType) {
    expect_ok(with_units("fn f(a: Meters) { var total = a; total += a; total *= a; }"));
}

TEST(Distinct, ConvertingBetweenDistinctTypesIsExplicit) {
    const Checked checked(
        with_units("fn f(m: Meters) { let ft = m as Feet; let id = 3 as UserId; }")
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("ft"), "Feet");
}

TEST(Distinct, NumericCastsGoThroughTheUnderlyingType) {
    expect_ok(with_units("fn f(m: Meters, id: UserId) { let a = m as i32; let b = id as u64; }"));
}

TEST(Distinct, GenericsTreatThemAsOrdinaryTypes) {
    const Checked checked(with_units(
        "fn same<T>(x: T, y: T) -> T;\n"
        "fn clamp<T: Ordered>(v: T, lo: T, hi: T) -> T;\n"
        "fn f(a: Meters, b: Meters) { let s = same(a, b); let c = clamp(a, b, a); }"
    ));

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("s"), "Meters");
    EXPECT_EQ(checked.binding_type("c"), "Meters");
}

TEST(Distinct, AliasesOfDistinctTypesStayTransparent) {
    expect_ok(with_units("type Length = Meters;\nfn f(a: Length, b: Meters) { let c = a + b; }"));
}

TEST(Distinct, FieldsAndContainersKeepTheirNames) {
    const Checked checked(with_units(
        "struct Trip { distance: Meters; }\n"
        "fn f(t: Trip) { let d = t.distance; let o: Option<Meters> = Some(d); }"
    ));

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("d"), "Meters");
}

TEST(Distinct, ImplicitConversionFromTheUnderlyingTypeIsRejected) {
    expect_errors(with_units("fn f() { let m: Meters = 1.5; }"), {"E-TYPE-MISMATCH"});
    expect_errors(with_units("fn f(raw: f64) { let m: Meters = raw; }"), {"E-TYPE-MISMATCH"});
}

TEST(Distinct, ImplicitConversionToTheUnderlyingTypeIsRejected) {
    expect_errors(with_units("fn f(m: Meters) { let raw: f64 = m; }"), {"E-TYPE-MISMATCH"});
    expect_errors(
        with_units("fn take(x: f64);\nfn f(m: Meters) { take(m); }"),
        {"E-TYPE-MISMATCH"}
    );
}

TEST(Distinct, DifferentDistinctTypesNeverMix) {
    expect_errors(
        with_units("fn f(m: Meters, ft: Feet) { let x = m + ft; }"),
        {"E-TYPE-BINARY-OP"}
    );
    expect_errors(
        with_units("fn f(m: Meters, ft: Feet) { let x: Feet = m; }"),
        {"E-TYPE-MISMATCH"}
    );
    expect_errors(
        with_units("fn f(m: Meters, ft: Feet) { let x = m == ft; }"),
        {"E-TYPE-BINARY-OP"}
    );
}

TEST(Distinct, MixingWithTheUnderlyingTypeInOperatorsIsRejected) {
    expect_errors(
        with_units("fn f(m: Meters, raw: f64) { let x = m + raw; }"),
        {"E-TYPE-BINARY-OP"}
    );
    expect_errors(with_units("fn f(m: Meters) { let x = m * 2.0; }"), {"E-TYPE-BINARY-OP"});
}

TEST(Distinct, OperatorsStillNeedTheUnderlyingCapability) {
    expect_errors(
        "distinct type Name = string_view;\nfn f(a: Name, b: Name) { let x = a + b; }",
        {"E-TYPE-BINARY-OP"}
    );
    expect_errors(with_units("fn f(m: Meters) { let x = !m; }"), {"E-TYPE-UNARY-OP"});
    expect_errors(with_units("fn f(m: Meters) { let x = ~m; }"), {"E-TYPE-UNARY-OP"});
    expect_errors(with_units("fn f(id: UserId) { let x = -id; }"), {"E-TYPE-UNARY-OP"});
}

TEST(Distinct, IndexesAndSizesNeedTheirPlainTypes) {
    expect_errors(
        "distinct type Slot = usize;\nfn f(xs: slice<i32>, i: Slot) -> i32 { return xs[i]; }",
        {"E-TYPE-MISMATCH"}
    );
    expect_ok(
        "distinct type Slot = usize;\nfn f(xs: slice<i32>, i: Slot) -> i32 { return xs[i as "
        "usize]; }"
    );
}

TEST(Distinct, BoundsLookThroughToTheUnderlyingType) {
    expect_errors(
        "distinct type Name = string_view;\n"
        "fn add<T: Add>(a: T, b: T) -> T;\n"
        "fn f(a: Name) { let s = add(a, a); }",
        {"E-TYPE-BOUND"}
    );
}

TEST(Distinct, MismatchMessagesNameTheDistinctType) {
    const Checked checked(with_units("fn f(m: Meters) { let raw: f64 = m; }"));

    ASSERT_EQ(checked.messages().size(), 1U);
    EXPECT_NE(checked.messages()[0].find("expected `f64`, found `Meters`"), std::string::npos);
}

}
