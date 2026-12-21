#include <gtest/gtest.h>

#include "lower_fixture.hpp"

namespace mosaic::mir {

TEST(LowerBasic, LetAndArithmeticAreChecked) {
    const Lowered lowered("fn f(a: i32, b: i32) -> i32 { let c = a + b; return c; }");
    expect_valid(lowered);

    const Body* body = lowered.find("f");
    ASSERT_NE(body, nullptr);
    EXPECT_EQ(body->arg_count, 2U);
    EXPECT_EQ(Lowered::terminators<Checked>(*body), 1U);
    EXPECT_EQ(Lowered::terminators<Return>(*body), 1U);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "checked Add(copy _1, copy _2)"));
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "trap(overflow)"));
}

TEST(LowerBasic, FloatArithmeticDoesNotTrap) {
    const Lowered lowered("fn f(a: f64, b: f64) -> f64 { return a * b; }");
    expect_valid(lowered);
    EXPECT_EQ(Lowered::terminators<Checked>(*lowered.find("f")), 0U);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "_0 = Mul(copy _1, copy _2)"));
}

TEST(LowerBasic, WrappingIntrinsicsLowerToPlainOperators) {
    const Lowered lowered(
        "fn f(a: u8, b: u8) -> u8 { return wrapping_add(a, b); }\n"
        "fn g(a: i32, b: i32) -> i32 { return wrapping_mul(wrapping_sub(a, b), b); }"
    );
    expect_valid(lowered);
    EXPECT_EQ(Lowered::terminators<Checked>(*lowered.find("f")), 0U);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "_0 = Add(copy _1, copy _2)"));
    EXPECT_EQ(Lowered::terminators<Checked>(*lowered.find("g")), 0U);
    EXPECT_TRUE(Lowered::has(lowered.text("g"), "Sub(copy _1, copy _2)"));
    EXPECT_TRUE(Lowered::has(lowered.text("g"), "Mul(copy _"));
}

TEST(LowerBasic, ConstantShiftsInRangeSkipChecks) {
    const Lowered lowered(
        "fn left(a: u32) -> u32 { return a << 31; }\n"
        "fn right(a: i32) -> i32 { return a >> 3; }\n"
        "fn dynamic(a: u32, b: u32) -> u32 { return a << b; }\n"
        "fn out_of_range(a: u32) -> u32 { return a << 32; }"
    );
    expect_valid(lowered);
    EXPECT_EQ(Lowered::terminators<Checked>(*lowered.find("left")), 0U);
    EXPECT_TRUE(Lowered::has(lowered.text("left"), "Shl(copy _1, const 31_i32)"));
    EXPECT_EQ(Lowered::terminators<Checked>(*lowered.find("right")), 0U);
    EXPECT_TRUE(Lowered::has(lowered.text("right"), "Shr(copy _1, const 3_i32)"));
    EXPECT_EQ(Lowered::terminators<Checked>(*lowered.find("dynamic")), 1U);
    EXPECT_EQ(Lowered::terminators<Checked>(*lowered.find("out_of_range")), 1U);
}

TEST(LowerBasic, NegativeLiteralsFold) {
    const Lowered lowered("fn f() -> i32 { return -5; }");
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "const -5_i32"));
    EXPECT_EQ(Lowered::terminators<Checked>(*lowered.find("f")), 0U);
}

TEST(LowerBasic, NegatingVariablesIsChecked) {
    const Lowered lowered("fn f(a: i32) -> i32 { return -a; }");
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "checked Sub(const 0_i32, copy _1)"));
}

TEST(LowerBasic, MoveVersusCopyFollowsCopyness) {
    const Lowered lowered(
        "struct Plain { a: i32; }\n"
        "struct Owner : Copy { a: i32; }\n"
        "fn take(p: Plain) {}\n"
        "fn dup(o: Owner) {}\n"
        "fn f(p: Plain, o: Owner, s: string) { take(p); dup(o); dup(o); }"
    );
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_TRUE(Lowered::has(text, "call take(move _1)"));
    EXPECT_EQ(Lowered::count(text, "call dup(copy _2)"), 2U);
}

TEST(LowerBasic, DerivedCopyAggregatesCopy) {
    const Lowered lowered(
        "struct P : Copy { x: i32; }\n"
        "fn use_it(p: P) {}\n"
        "fn f(p: P) { use_it(p); use_it(p); }"
    );
    expect_valid(lowered);
    EXPECT_EQ(Lowered::count(lowered.text("f"), "call use_it(copy _1)"), 2U);
}

TEST(LowerBasic, StructLiteralAndFieldAccess) {
    const Lowered lowered(
        "struct P { x: i32; y: i32; }\n"
        "fn f() -> i32 { let p = P { y: 2, x: 1 }; return p.y; }"
    );
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_TRUE(Lowered::has(text, "P { const 1_i32, const 2_i32 }"));
    EXPECT_TRUE(Lowered::has(text, "_0 = copy _1.1"));
}

TEST(LowerBasic, MethodCallsBorrowTheReceiver) {
    const Lowered lowered(
        "struct C { v: u64; fn bump(&mut self) { v += 1; } fn get(&self) -> u64 { return v; } }\n"
        "fn f() -> u64 { var c = C { v: 0 }; c.bump(); return c.get(); }"
    );
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_TRUE(Lowered::has(text, "&mut _1"));
    EXPECT_TRUE(Lowered::has(text, "call C.bump("));
    EXPECT_TRUE(Lowered::has(text, "call C.get("));
}

TEST(LowerBasic, ImplicitSelfFieldsAreProjections) {
    const Lowered lowered("struct C { v: u64; fn get(&self) -> u64 { return v; } }");
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("get"), "_0 = copy (*_1).0"));
}

TEST(LowerBasic, GenericCallsCarryTypeArguments) {
    const Lowered lowered(
        "fn id<T>(x: T) -> T { return x; }\n"
        "fn f() -> i32 { return id(3); }"
    );
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "call id::<T = i32>(const 3_i32)"));
}

TEST(LowerBasic, GenericCallsInferTypeArgumentsFromBounds) {
    const Lowered lowered(
        "interface Source<Item> { fn get(&self) -> Item; }\n"
        "struct One : Copy, Source<i32> { value: i32; pub fn get(&self) -> i32 { return "
        "self.value; } }\n"
        "fn consume<S: Source<T>, T>(source: S) {}\n"
        "fn f(source: One) { consume(source); }"
    );
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "call consume::<S = One, T = i32>(copy _1)"));
}

TEST(LowerBasic, VariantConstructorsAreAggregates) {
    const Lowered lowered("fn f(x: i32) -> Option<i32> { return Some(x); }");
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "Option<i32>::Some { copy _1 }"));
}

TEST(LowerBasic, IndexingChecksBounds) {
    const Lowered lowered("fn f(xs: slice<i32>, i: usize) -> i32 { return xs[i]; }");
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_TRUE(Lowered::has(text, "len(_1)"));
    EXPECT_TRUE(Lowered::has(text, "trap(bounds_check)"));
    EXPECT_TRUE(Lowered::has(text, "_1[_2]"));
}

TEST(LowerBasic, ConstantIndexIntoArrayNeedsNoCheck) {
    const Lowered lowered("fn f(xs: i32[4]) -> i32 { return xs[2]; }");
    expect_valid(lowered);
    EXPECT_FALSE(Lowered::has(lowered.text("f"), "trap(bounds_check)"));
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "unchecked"));
}

TEST(LowerBasic, ConstEvaluatedIndexIntoArrayNeedsNoCheck) {
    const Lowered lowered(
        "const I: usize = 1;\n"
        "fn f(xs: i32[4]) -> i32 { return xs[I] + xs[1 + 1]; }"
    );
    expect_valid(lowered);
    EXPECT_FALSE(Lowered::has(lowered.text("f"), "trap(bounds_check)"));
    EXPECT_EQ(Lowered::count(lowered.text("f"), "unchecked"), 2U);
}

TEST(LowerBasic, ConstantIndexIntoSlicesNeedsCheck) {
    const Lowered lowered("fn f(xs: slice<i32>) -> i32 { return xs[1]; }");
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "trap(bounds_check)"));
}

TEST(LowerBasic, SlicingChecksBothEnds) {
    const Lowered lowered(
        "fn f(xs: slice<i32>, a: usize, b: usize) -> slice<i32> { return xs[a:b]; }"
    );
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_TRUE(Lowered::has(text, "subslice("));
    EXPECT_TRUE(Lowered::has(text, "trap(slice_range)"));
}

TEST(LowerBasic, ArrayLengthLowersToLen) {
    const Lowered lowered("fn f(xs: slice<i32>) -> usize { return xs.length; }");
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "_0 = len(_1)"));
}

TEST(LowerBasic, CastsCarryTheirKind) {
    const Lowered lowered("fn f(a: i32) -> f64 { return a as f64; }");
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "as f64 (int_to_float)"));
}

TEST(LowerBasic, CoercionsAreExplicit) {
    const Lowered lowered(
        "fn read(x: &i32) {}\n"
        "fn f(x: &mut i32) { read(x); }"
    );
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "(coerce)"));
}

TEST(LowerBasic, UnsafeBlocksAreOnlyScoping) {
    const Lowered lowered("fn f(p: raw<i32>) -> i32 { unsafe { return *p; } }");
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "(*_1)"));
}

TEST(LowerBasic, StringAndCharLiterals) {
    const Lowered lowered("fn f() { let s = \"hi\"; let c = 'x'; }");
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "const \"hi\""));
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "char(120)"));
}

TEST(LowerBasic, ViewPartsBuildViews) {
    const Lowered lowered(
        "fn a(p: raw<u8>) -> string_view { return unsafe { string_view_from_parts(p, 4) }; }\n"
        "fn b(p: raw<u8>) -> byte_view { return unsafe { byte_view_from_parts(p, 4) }; }"
    );

    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("a"), "view_parts(copy _1, const 4_usize)"));
    EXPECT_TRUE(Lowered::has(lowered.text("b"), "view_parts(copy _1, const 4_usize)"));
}

TEST(LowerBasic, DistinctIntegersKeepCheckedArithmetic) {
    const Lowered lowered(
        "distinct type Slot = u32;\nfn f(a: Slot, b: Slot) -> Slot { return a + b; }"
    );
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "checked Add(copy _1, copy _2)"));
}

TEST(LowerBasic, DistinctFloatsUsePlainArithmetic) {
    const Lowered lowered(
        "distinct type Meters = f64;\nfn f(a: Meters, b: Meters) -> Meters { return a * b; }"
    );
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "Mul(copy _1, copy _2)"));
}

TEST(LowerBasic, DistinctCastsToTheUnderlyingTypeAreRepresentationChanges) {
    const Lowered lowered(
        "distinct type Meters = f64;\n"
        "fn f(m: Meters) -> f64 { return m as f64; }\n"
        "fn g(x: f64) -> Meters { return x as Meters; }"
    );
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "(coerce)"));
    EXPECT_TRUE(Lowered::has(lowered.text("g"), "(coerce)"));
}

TEST(LowerBasic, DistinctNumericCastsUseTheUnderlyingKinds) {
    const Lowered lowered("distinct type Slot = u32;\nfn f(s: Slot) -> f64 { return s as f64; }");
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "(int_to_float)"));
}

TEST(LowerBasic, NarrowingCastsTrapWhenTheValueDoesNotFit) {
    const Lowered lowered("fn f(x: i32) -> u8 { return x as u8; }");
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_TRUE(Lowered::has(text, "trap(cast_range)"));
    EXPECT_TRUE(Lowered::has(text, "Eq(copy _"));
    EXPECT_TRUE(Lowered::has(text, "Ge(copy _1, const 0_i32)"));
    EXPECT_EQ(Lowered::terminators<Branch>(*lowered.find("f")), 2U);
}

TEST(LowerBasic, SameSignNarrowingNeedsOnlyTheRoundTrip) {
    const Lowered lowered("fn f(x: u64) -> u16 { return x as u16; }");
    expect_valid(lowered);
    EXPECT_EQ(Lowered::terminators<Branch>(*lowered.find("f")), 1U);
}

TEST(LowerBasic, SignChangesAtEqualWidthAreChecked) {
    const Lowered unsigned_to_signed("fn f(x: u32) -> i32 { return x as i32; }");
    expect_valid(unsigned_to_signed);
    EXPECT_TRUE(Lowered::has(unsigned_to_signed.text("f"), "Ge(copy _"));
    EXPECT_EQ(Lowered::terminators<Branch>(*unsigned_to_signed.find("f")), 1U);

    const Lowered signed_to_unsigned("fn f(x: i64) -> u64 { return x as u64; }");
    expect_valid(signed_to_unsigned);
    EXPECT_TRUE(Lowered::has(signed_to_unsigned.text("f"), "Ge(copy _1, const 0_i64)"));
}

TEST(LowerBasic, WideningCastsStayUnchecked) {
    const Lowered lowered(
        "fn f(a: u8, b: i16) -> i64 { let x = a as u32; let y = a as i16; return b as i64; }"
    );
    expect_valid(lowered);
    EXPECT_EQ(Lowered::terminators<Branch>(*lowered.find("f")), 0U);
    EXPECT_FALSE(Lowered::has(lowered.text("f"), "cast_range"));
}

TEST(LowerBasic, ConstantsThatFitAreNotChecked) {
    const Lowered lowered("fn f() -> u8 { return 200 as u8; }");
    expect_valid(lowered);
    EXPECT_EQ(Lowered::terminators<Branch>(*lowered.find("f")), 0U);
}

TEST(LowerBasic, ConstantsThatDoNotFitStillTrap) {
    const Lowered lowered("fn f() -> u8 { return 300 as u8; }");
    expect_valid(lowered);
    EXPECT_GE(Lowered::terminators<Branch>(*lowered.find("f")), 1U);

    const Lowered negative("fn f() -> u32 { return -1 as u32; }");
    expect_valid(negative);
    EXPECT_GE(Lowered::terminators<Branch>(*negative.find("f")), 1U);
}

TEST(LowerBasic, NegativeConstantsFitSignedTargets) {
    const Lowered lowered("fn f() -> i8 { return -128 as i8; }");
    expect_valid(lowered);
    EXPECT_EQ(Lowered::terminators<Branch>(*lowered.find("f")), 0U);
}

TEST(LowerBasic, DistinctIntegersAreCheckedLikeTheirUnderlyingType) {
    const Lowered lowered("distinct type Slot = u32;\nfn f(s: Slot) -> u8 { return s as u8; }");
    expect_valid(lowered);
    EXPECT_TRUE(Lowered::has(lowered.text("f"), "trap(cast_range)"));
}

TEST(LowerBasic, FloatAndPointerCastsAreNotRangeChecked) {
    const Lowered lowered("fn f(x: f64) -> f32 { return x as f32; }");
    expect_valid(lowered);
    EXPECT_FALSE(Lowered::has(lowered.text("f"), "cast_range"));
}

TEST(LowerBasic, AssertAndUnreachableTrap) {
    const Lowered lowered("fn f(x: bool) { assert(x); unreachable(); }");
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_TRUE(Lowered::has(text, "trap(assert_failed)"));
    EXPECT_TRUE(Lowered::has(text, "trap(unreachable)"));
}

TEST(LowerBasic, PrintLowersToABuiltinCallThatVerifies) {
    const Lowered lowered("fn f(x: i32, s: string_view) { print(x, s); print(2); }");
    expect_valid(lowered);

    const std::string text = lowered.text("f");
    EXPECT_TRUE(Lowered::has(text, "call print(copy _1, copy _2)"));
    EXPECT_TRUE(Lowered::has(text, "call print(const 2_i32)"));
}

TEST(LowerBasic, EveryBodyIsTerminated) {
    const Lowered lowered("fn f(a: bool) -> i32 { if a { return 1; } else { return 2; } }");
    expect_valid(lowered);
    for (const BasicBlock& block : lowered.find("f")->blocks) {
        EXPECT_FALSE(std::holds_alternative<Unterminated>(block.terminator.data));
    }
}

}
