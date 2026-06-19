#include <gtest/gtest.h>

#include "check_fixture.hpp"

namespace mosaic::sema {

TEST(Export, AcceptedSignatures) {
    expect_ok(
        "@export(\"f\") fn f(a: i32, b: f64, c: bool, d: char) -> i64 { return a as i64; }\n"
        "@export(\"g\") fn g(a: usize, b: isize, c: u8) -> usize { return a; }\n"
        "@export(\"h\") fn h(a: &i32, b: &mut i32, c: raw<i32>) {}\n"
        "@export(\"i\") fn i(a: Option<&i32>, b: Option<&mut i32>) -> Option<&i32> { return a; }\n"
        "@export(\"j\") fn j(a: c_string_view, b: string_view) -> c_string_view { return a; }\n"
        "@export(\"jb\") fn jb(a: byte_view) -> byte_view { return a; }\n"
        "@export(\"k\") fn k(a: slice<i32>, b: slice_mut<u8>) -> slice<i32> { return a; }\n"
        "@export(\"l\") fn l() {}\n"
        "enum Mode { Off, Slow, Fast }\n"
        "@export(\"m\") fn m(a: Mode, p: raw<void>) -> Mode { return a; }\n"
        "@repr(C) struct P { x: i32; y: f64; }\n"
        "@repr(C) struct Q { p: P; values: i32[2]; link: raw<P>; }\n"
        "@export(\"n\") fn n(q: Q, p: &P) -> P { return P { x: p.x, y: p.y }; }\n"
        "@export(\"o\") fn o(a: Option<i32>, b: Result<i32, i32>) -> Result<i32, i32> { return b; "
        "}\n"
        "@export(\"p\") fn p(a: Option<P>, b: Result<P, i32>) -> Option<P> { return a; }\n"
        "@repr(C, packed) struct Packed { a: u8; b: u32; }\n"
        "@repr(C, align(16)) struct Aligned { a: u8; b: u64; }\n"
        "@export(\"q\") fn q(a: Packed, b: Aligned) -> Packed { return a; }\n"
    );
}

TEST(Export, AcceptsEnumsWithPayloads) {
    expect_ok(
        "enum Shape { Dot, Circle(i32), Rect(i32, i32) }\n"
        "@export(\"a\") fn a(v: Shape, p: &Shape, r: raw<Shape>) -> Shape { return v; }\n"
        "@repr(C) struct P { x: i32; y: f64; }\n"
        "enum Event { Empty, Point(P), Link(&P), Quad(i32, i32) }\n"
        "@export(\"b\") fn b(v: Event) -> Event { return v; }\n"
        "@export(\"c\") fn c(v: &mut Event) {}\n"
    );
}

TEST(Export, RejectsUnsupportedTypes) {
    expect_errors(
        "struct Point { x: i32; }\n@export(\"f\") fn f(p: Point) -> i32 { return p.x; }",
        {"E-TYPE-EXPORT"}
    );
    expect_errors("@export(\"f\") fn f(s: string) {}", {"E-TYPE-EXPORT"});
    expect_errors("@export(\"f\") fn f(v: Option<string>) {}", {"E-TYPE-EXPORT"});
    expect_errors("@export(\"f\") fn f(v: Result<i32, string>) {}", {"E-TYPE-EXPORT"});
    expect_errors("@export(\"f\") fn f(v: Result<i32, slice<i32>>) {}", {"E-TYPE-EXPORT"});
    expect_errors("@export(\"f\") fn f(v: Option<raw<i32>>) {}", {"E-TYPE-EXPORT"});
    expect_errors("@export(\"f\") fn f(v: &Option<i32>) {}", {"E-TYPE-EXPORT"});
    expect_errors("@export(\"f\") fn f(v: &Result<i32, i32>) {}", {"E-TYPE-EXPORT"});
    expect_errors(
        "enum Holder<T> { Empty(i32) }\n@export(\"f\") fn f(v: Holder<i32>) {}",
        {"E-TYPE-EXPORT"}
    );
    expect_errors("enum Bad { A(string) }\n@export(\"f\") fn f(v: Bad) {}", {"E-TYPE-EXPORT"});
    expect_errors("enum Bad { A(slice<i32>) }\n@export(\"f\") fn f(v: Bad) {}", {"E-TYPE-EXPORT"});
    expect_errors("enum Bad { A(Option<i32>) }\n@export(\"f\") fn f(v: Bad) {}", {"E-TYPE-EXPORT"});
    expect_errors(
        "enum Bad { A(Result<i32, i32>) }\n@export(\"f\") fn f(v: Bad) {}",
        {"E-TYPE-EXPORT"}
    );
    expect_errors(
        "struct Plain { x: i32; }\nenum Bad { A(Plain) }\n@export(\"f\") fn f(v: Bad) {}",
        {"E-TYPE-EXPORT"}
    );
    expect_errors(
        "enum Bad { A(fn(i32) -> i32) }\n@export(\"f\") fn f(v: Bad) {}",
        {"E-TYPE-EXPORT"}
    );
    expect_errors("enum Bad { A(i32[2]) }\n@export(\"f\") fn f(v: Bad) {}", {"E-TYPE-EXPORT"});
    expect_errors(
        "enum Nested { A(i32) }\nenum Bad { B(Nested) }\n@export(\"f\") fn f(v: Bad) {}",
        {"E-TYPE-EXPORT"}
    );
    expect_errors("@export(\"f\") fn f(v: &c_string_view) {}", {"E-TYPE-EXPORT"});
    expect_errors("@export(\"f\") fn f(v: &string_view) {}", {"E-TYPE-EXPORT"});
    expect_errors("@export(\"f\") fn f(v: &byte_view) {}", {"E-TYPE-EXPORT"});
    expect_errors("@export(\"f\") fn f(v: &Option<&i32>) {}", {"E-TYPE-EXPORT"});
    expect_errors("@export(\"f\") fn f(v: fn(i32) -> i32) {}", {"E-TYPE-EXPORT"});
    expect_errors(
        "@repr(C) struct Bad { name: string_view; }\n@export(\"f\") fn f(v: Bad) {}",
        {"E-TYPE-EXPORT"}
    );
    expect_errors(
        "@repr(C) struct Bad { values: slice<i32>; }\n@export(\"f\") fn f(v: Bad) {}",
        {"E-TYPE-EXPORT"}
    );
    expect_errors(
        "@repr(C) struct Bad { value: Option<&i32>; }\n@export(\"f\") fn f(v: Bad) {}",
        {"E-TYPE-EXPORT"}
    );
    expect_errors(
        "struct Point { x: i32; }\n@export(\"f\") fn f(v: slice<Point>) {}",
        {"E-TYPE-EXPORT"}
    );
    expect_errors(
        "@repr(union) struct U { x: i32; y: f64; }\n@export(\"f\") fn f(v: U) {}",
        {"E-TYPE-EXPORT"}
    );
    expect_errors(
        "@repr(union) struct U { x: i32; y: f64; }\n@export(\"f\") fn f(v: raw<U>) {}",
        {"E-TYPE-EXPORT"}
    );
}

TEST(Export, RejectsBadReprArguments) {
    expect_errors("@repr(packed)\nstruct S { x: i32; }", {"E-TYPE-REPR"});
    expect_errors("@repr()\nstruct S { x: i32; }", {"E-TYPE-REPR"});
    expect_errors("@repr(C, C)\nstruct S { x: i32; }", {"E-TYPE-REPR"});
    expect_errors("@repr(C)\nenum E { A }", {"E-TYPE-REPR"});
    expect_errors("@repr(union)\nenum E { A }", {"E-TYPE-REPR"});
    expect_errors("@repr(union) @repr(union)\nstruct S { x: i32; }", {"E-TYPE-REPR"});
    expect_errors("@repr(C) @repr(union)\nstruct S { x: i32; }", {"E-TYPE-REPR"});
    expect_errors("@repr(union, C)\nstruct S { x: i32; }", {"E-TYPE-REPR"});
}

TEST(Export, PlainStructsStayRejected) {
    expect_errors(
        "@repr(C) struct Good { x: i32; }\nstruct Plain { x: i32; }\n"
        "@export(\"f\") fn f(v: Plain) {}",
        {"E-TYPE-EXPORT"}
    );
}

TEST(Export, RejectsGenericAndMethod) {
    expect_errors("@export(\"f\") fn f<T>(v: T) {}", {"E-TYPE-EXPORT"});
    expect_errors(
        "struct S { x: i32; }\nextend S { @export(\"f\") fn f(&self) {} }",
        {"E-TYPE-EXPORT"}
    );
}

TEST(Export, RejectsMalformedAttributes) {
    expect_errors("@export fn f() {}", {"E-TYPE-EXPORT"});
    expect_errors("@export() fn f() {}", {"E-TYPE-EXPORT"});
    expect_errors("@export(1) fn f() {}", {"E-TYPE-EXPORT"});
    expect_errors("@export(\"9bad\") fn f() {}", {"E-TYPE-EXPORT"});
    expect_errors("@export(\"a\") @export(\"b\") fn f() {}", {"E-TYPE-EXPORT"});
    expect_errors("@export(\"same\") fn f() {}\n@export(\"same\") fn g() {}", {"E-TYPE-EXPORT"});
    expect_errors("@export(\"f\") fn f();", {"E-TYPE-EXPORT"});
}

TEST(Export, AcceptsDistinctScalars) {
    expect_ok(
        "distinct type ItemId = i32;\n"
        "@export(\"f\") fn f(value: ItemId) -> ItemId { return value; }"
    );
}

TEST(Export, RejectsDistinctUnsupportedUnderlying) {
    expect_errors(
        "distinct type Name = string;\n"
        "@export(\"f\") fn f(value: Name) {}",
        {"E-TYPE-EXPORT"}
    );
}

}
