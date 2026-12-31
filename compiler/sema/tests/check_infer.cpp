#include <gtest/gtest.h>

#include "check_fixture.hpp"

namespace mosaic::sema {

TEST(Infer, IntegerLiteralDefaultsToI32) {
    const Checked checked("fn main() { let x = 5; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "i32");
}

TEST(Infer, FloatLiteralDefaultsToF64) {
    const Checked checked("fn main() { let x = 2.5; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "f64");
}

TEST(Infer, SuffixesPickTheType) {
    const Checked checked(
        "fn main() { let a = 7u8; let b = 7i64; let c = 1.5f32; let d = 9usize; let e = 3isize; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a"), "u8");
    EXPECT_EQ(checked.binding_type("b"), "i64");
    EXPECT_EQ(checked.binding_type("c"), "f32");
    EXPECT_EQ(checked.binding_type("d"), "usize");
    EXPECT_EQ(checked.binding_type("e"), "isize");
}

TEST(Infer, AnnotationDrivesLiteralType) {
    const Checked checked("fn main() { let a: u8 = 200; let b: f32 = 1.5; var c: i16 = -4; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a"), "u8");
    EXPECT_EQ(checked.binding_type("b"), "f32");
    EXPECT_EQ(checked.binding_type("c"), "i16");
}

TEST(Infer, ArrayRepeatResolvesElementType) {
    const Checked checked(
        "fn main() { let a = [None; 2]; let b: Option<i32>[2] = a; let c: u8[3] = [1; 3]; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a"), "Option<i32>[2]");
    EXPECT_EQ(checked.binding_type("c"), "u8[3]");
}

TEST(Infer, ArrayRepeatRejectsNonCopyElementAfterInference) {
    expect_errors(
        "struct Owned { x: i32; }\nfn main() { let a = [None; 2]; let b: Option<Owned>[2] = a; }",
        {"E-TYPE-COPY"}
    );
    expect_errors(
        "struct Owned { x: i32; }\nfn main() { let a = [Owned { x: 1 }; 2]; }",
        {"E-TYPE-COPY"}
    );
}

TEST(Infer, ArrayRepeatChecksLengthAndElementType) {
    expect_errors("fn main() { let a: u8[3] = [1u8; 4]; }", {"E-TYPE-MISMATCH"});
    expect_errors("fn main() { let a: u8[3] = [1u16; 3]; }", {"E-TYPE-MISMATCH"});
}

TEST(Infer, LaterUseRefinesLiteralType) {
    const Checked checked("fn take(x: u16) {}\nfn main() { let a = 5; take(a); }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a"), "u16");
}

TEST(Infer, BooleansCharsAndStrings) {
    const Checked checked("fn main() { let a = true; let b = 'x'; let c = \"hi\"; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a"), "bool");
    EXPECT_EQ(checked.binding_type("b"), "char");
    EXPECT_EQ(checked.binding_type("c"), "string_view");
}

TEST(Infer, CopyingBindingKeepsType) {
    const Checked checked("fn main() { let a: u32 = 1; let b = a; var c = b; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("c"), "u32");
}

TEST(Infer, LiteralOutOfRangeForAnnotation) {
    expect_errors("fn main() { let x: u8 = 300; }", {"E-TYPE-LITERAL-RANGE"});
}

TEST(Infer, LiteralOutOfRangeForSuffix) {
    expect_errors("fn main() { let x = 300u8; }", {"E-TYPE-LITERAL-RANGE"});
    expect_errors("fn main() { let x = 128i8; }", {"E-TYPE-LITERAL-RANGE"});
}

TEST(Infer, SignedBoundaryLiterals) {
    expect_ok("fn main() { let a = 127i8; let b = -128i8; let c = 32767i16; let d = -32768i16; }");
    expect_errors("fn main() { let x = -129i8; }", {"E-TYPE-LITERAL-RANGE"});
}

TEST(Infer, UnsignedBoundaryLiterals) {
    expect_ok("fn main() { let a = 255u8; let b = 65535u16; let c = 18446744073709551615u64; }");
    expect_errors("fn main() { let x = 256u8; }", {"E-TYPE-LITERAL-RANGE"});
}

TEST(Infer, DefaultedLiteralChecksAgainstI32) {
    expect_errors("fn main() { let x = 3000000000; }", {"E-TYPE-LITERAL-RANGE"});
    expect_ok("fn main() { let x = 2147483647; }");
}

TEST(Infer, NegatingUnsignedLiteralIsRejected) {
    expect_errors("fn main() { let x = -1u8; }", {"E-TYPE-UNARY-OP"});
    expect_ok("fn main() { let x = -0u8; }");
}

TEST(Infer, LiteralRangeUsesTheArgumentType) {
    expect_errors("fn take(x: u8) {}\nfn main() { take(256); }", {"E-TYPE-LITERAL-RANGE"});
}

TEST(Infer, IntegerLiteralIsNotAFloat) {
    expect_errors("fn main() { let x: f32 = 1; }", {"E-TYPE-MISMATCH"});
}

TEST(Infer, FloatLiteralIsNotAnInteger) {
    expect_errors("fn main() { let x: i32 = 1.5; }", {"E-TYPE-MISMATCH"});
}

TEST(Infer, AnnotationMismatch) {
    expect_errors("fn main() { let x: bool = 5; }", {"E-TYPE-MISMATCH"});
    expect_errors("fn main() { let x: i32 = \"s\"; }", {"E-TYPE-MISMATCH"});
}

TEST(Infer, SuffixAgainstAnnotationMismatch) {
    expect_errors("fn main() { let x: u16 = 5u8; }", {"E-TYPE-MISMATCH"});
}

TEST(Infer, UninferredLocalIsReported) {
    expect_errors("fn main() { let x = None; }", {"E-TYPE-INFER"});
}

TEST(Infer, DeclaredWithoutInitializer) {
    const Checked checked("fn main() { var x: i64; x = 4; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "i64");
}

TEST(Infer, UnitAndOptionVariantsInferFromContext) {
    const Checked checked("fn main() { let a: Option<u8> = None; let b: Option<u8> = Some(3); }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a"), "Option<u8>");
    EXPECT_EQ(checked.binding_type("b"), "Option<u8>");
}

TEST(Infer, SomeOfLiteralChecksPayloadRange) {
    expect_errors("fn main() { let a: Option<u8> = Some(300); }", {"E-TYPE-LITERAL-RANGE"});
}

TEST(Infer, CAliasesAreDistinctTypes) {
    expect_errors("fn main() { let a: c_int = 1; let b: i32 = a; }", {"E-TYPE-MISMATCH"});
    expect_ok("fn main() { let a: c_int = 1; let b = a as i32; }");
}

TEST(Infer, CharIsNotCChar) {
    expect_errors("fn main() { let a: c_char = 'x'; }", {"E-TYPE-MISMATCH"});
}

TEST(Infer, ByteLiteralAnnotation) {
    expect_ok("fn main() { let a: byte = 7; }");
}

TEST(Infer, ArraysInferElementType) {
    const Checked checked("fn main() { let a = [1, 2, 3]; let b: u8[2] = [1, 2]; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a"), "i32[3]");
    EXPECT_EQ(checked.binding_type("b"), "u8[2]");
}

TEST(Infer, ArrayElementsMustAgree) {
    expect_errors("fn main() { let a = [1, true]; }", {"E-TYPE-MISMATCH"});
}

TEST(Infer, ArrayLengthMustMatchAnnotation) {
    expect_errors("fn main() { let a: i32[3] = [1, 2]; }", {"E-TYPE-MISMATCH"});
}

TEST(Infer, ArrayLengthUsesConstants) {
    const Checked checked("const N: usize = 4;\nfn main() { let a: u8[N] = [1, 2, 3, 4]; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a"), "u8[4]");
}

TEST(Infer, ArrayLengthMustBeConstant) {
    expect_errors("fn main() { var n = 3; var a: u8[n]; }", {"E-TYPE-ARRAY-LENGTH"});
}

TEST(Infer, RawAndSliceAnnotations) {
    const Checked checked(
        "fn f(a: raw<u8>, b: slice<i32>, c: slice_mut<u8>, d: &mut f32, e: &bool) {}"
    );

    expect_ok(checked);
}

TEST(Infer, ConstItemsAreChecked) {
    expect_ok("const LIMIT: usize = 256;");
    expect_errors("const LIMIT: u8 = 256;", {"E-TYPE-LITERAL-RANGE"});
    expect_errors("const FLAG: bool = 3;", {"E-TYPE-MISMATCH"});
}

TEST(Infer, ConstUsesKeepDeclaredType) {
    const Checked checked("const LIMIT: usize = 256;\nfn main() { let x = LIMIT; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "usize");
}

TEST(Infer, TypeAliasesAreTransparent) {
    const Checked checked("type Meters = f32;\nfn main() { let x: Meters = 1.5; let y: f32 = x; }");

    expect_ok(checked);
}

TEST(Infer, TestItemsAreChecked) {
    expect_errors("test \"bad\" { let x: bool = 1; }", {"E-TYPE-MISMATCH"});
}

TEST(Infer, UnknownStdTypesAreOpaque) {
    expect_ok("fn main() { var v: Vec<i32>; var m: Map<string, i32>; }");
}

TEST(Infer, OpaqueValuesDoNotCascade) {
    expect_ok(
        "fn make() -> Vec<i32>;\n"
        "fn main() { let v = make(); v.push(1); let n = v.len() + 1; let q = v[0] * 2; }"
    );
}

TEST(Infer, GenericArgumentCountIsChecked) {
    expect_errors("fn f(x: Option<i32, i32>) {}", {"E-TYPE-GENERIC-ARITY"});
    expect_errors("fn f(x: Option) {}", {"E-TYPE-GENERIC-ARITY"});
    expect_errors("fn f(x: slice<u8, u8>) {}", {"E-TYPE-GENERIC-ARITY"});
}

}
