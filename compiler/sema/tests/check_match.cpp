#include <gtest/gtest.h>

#include "check_fixture.hpp"

namespace mosaic::sema {

namespace {

std::string shapes() {
    return "enum Shape { Circle(f32), Rect { w: f32, h: f32 }, Empty }\n";
}

std::string colors() {
    return "enum Color { Red, Green, Blue }\n";
}

}

TEST(Match, ExhaustiveEnum) {
    expect_ok(
        shapes() +
        "fn f(s: Shape) -> f32 { return match s { Shape.Circle(r) => r, "
        "Shape.Rect { w, h } => w * h, Shape.Empty => 0.0 }; }"
    );
}

TEST(Match, MissingVariantsAreListed) {
    const Checked checked(
        shapes() + "fn f(s: Shape) -> f32 { return match s { Shape.Circle(r) => r }; }"
    );

    ASSERT_EQ(checked.codes(), errors({"E-TYPE-NONEXHAUSTIVE"}));
    EXPECT_NE(checked.messages()[0].find("`Rect`"), std::string::npos);
    EXPECT_NE(checked.messages()[0].find("`Empty`"), std::string::npos);
    EXPECT_EQ(checked.messages()[0].find("`Circle`"), std::string::npos);
}

TEST(Match, WildcardCoversTheRest) {
    expect_ok(shapes() + "fn f(s: Shape) -> u8 { return match s { Shape.Empty => 0, _ => 1 }; }");
}

TEST(Match, BindingCoversTheRest) {
    expect_ok(
        shapes() + "fn f(s: Shape) -> u8 { return match s { Shape.Empty => 0, other => 1 }; }"
    );
}

TEST(Match, OrPatternsCoverSeveralVariants) {
    expect_ok(
        colors() +
        "fn f(c: Color) -> u8 { return match c { Color.Red | Color.Green => 0, Color.Blue => 1 }; }"
    );
}

TEST(Match, OrPatternStillMissingVariant) {
    expect_errors(
        colors() + "fn f(c: Color) -> u8 { return match c { Color.Red | Color.Green => 0 }; }",
        {"E-TYPE-NONEXHAUSTIVE"}
    );
}

TEST(Match, GuardedArmsDoNotCount) {
    expect_errors(
        colors() +
            "fn f(c: Color, k: bool) -> u8 { return match c { Color.Red if k => 0, Color.Green => "
            "1, "
            "Color.Blue => 2 }; }",
        {"E-TYPE-NONEXHAUSTIVE"}
    );
}

TEST(Match, BoolExhaustiveness) {
    expect_ok("fn f(b: bool) -> u8 { return match b { true => 1, false => 0 }; }");

    const Checked checked("fn f(b: bool) -> u8 { return match b { true => 1 }; }");
    ASSERT_EQ(checked.codes(), errors({"E-TYPE-NONEXHAUSTIVE"}));
    EXPECT_NE(checked.messages()[0].find("`false`"), std::string::npos);
}

TEST(Match, IntegersNeedAWildcard) {
    expect_ok("fn f(n: i32) -> u8 { return match n { 0 => 1, 1 | 2 => 2, _ => 3 }; }");

    const Checked checked("fn f(n: i32) -> u8 { return match n { 0 => 1, 1 => 2 }; }");
    ASSERT_EQ(checked.codes(), errors({"E-TYPE-NONEXHAUSTIVE"}));
    EXPECT_NE(checked.messages()[0].find("`_`"), std::string::npos);
}

TEST(Match, NegativeAndCharLiterals) {
    expect_ok("fn f(n: i32) -> u8 { return match n { -1 => 1, 0 => 2, _ => 3 }; }");
    expect_ok("fn f(c: char) -> u8 { return match c { 'a' => 1, _ => 2 }; }");
}

TEST(Match, StringLiteralsNeedAWildcard) {
    expect_ok("fn f(s: string_view) -> u8 { return match s { \"a\" => 1, _ => 2 }; }");
    expect_errors(
        "fn f(s: string_view) -> u8 { return match s { \"a\" => 1 }; }",
        {"E-TYPE-NONEXHAUSTIVE"}
    );
}

TEST(Match, OptionExhaustiveness) {
    expect_ok("fn f(o: Option<u8>) -> u8 { return match o { Some(v) => v, None => 0 }; }");
    expect_errors(
        "fn f(o: Option<u8>) -> u8 { return match o { Some(v) => v }; }",
        {"E-TYPE-NONEXHAUSTIVE"}
    );
}

TEST(Match, ResultExhaustiveness) {
    expect_ok("fn f(r: Result<u8, bool>) -> u8 { return match r { Ok(v) => v, Err(e) => 0 }; }");
    expect_errors(
        "fn f(r: Result<u8, bool>) -> u8 { return match r { Ok(v) => v }; }",
        {"E-TYPE-NONEXHAUSTIVE"}
    );
}

TEST(Match, NestedPatternsAreChecked) {
    expect_ok(
        "fn f(o: Option<Option<u8>>) -> u8 { return match o { Some(Some(v)) => v, Some(None) => 1, "
        "None => 2 }; }"
    );

    const Checked checked(
        "fn f(o: Option<Option<u8>>) -> u8 { return match o { Some(Some(v)) => v, None => 2 }; }"
    );
    ASSERT_EQ(checked.codes(), errors({"E-TYPE-NONEXHAUSTIVE"}));
}

TEST(Match, NestedBoolPayloads) {
    expect_ok(
        "fn f(o: Option<bool>) -> u8 { return match o { Some(true) => 1, Some(false) => 2, None => "
        "3 }; }"
    );
    expect_errors(
        "fn f(o: Option<bool>) -> u8 { return match o { Some(true) => 1, None => 3 }; }",
        {"E-TYPE-NONEXHAUSTIVE"}
    );
}

TEST(Match, MatchingThroughReferences) {
    expect_ok(
        shapes() +
        "fn area(s: &Shape) -> f32 { return match s { Shape.Circle(r) => 3.14159 * *r * *r, "
        "Shape.Rect { w, h } => *w * *h, Shape.Empty => 0.0 }; }"
    );
}

TEST(Match, EmptyMatchOnEnumIsNonExhaustive) {
    expect_errors(colors() + "fn f(c: Color) { match c { } }", {"E-TYPE-NONEXHAUSTIVE"});
}

TEST(Match, UnreachableArmWarns) {
    const Checked checked(
        colors() + "fn f(c: Color) -> u8 { return match c { _ => 0, Color.Red => 1 }; }"
    );

    EXPECT_TRUE(checked.codes().empty());
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-UNREACHABLE-ARM"}));
}

TEST(Match, DuplicateArmWarns) {
    const Checked checked(
        colors() +
        "fn f(c: Color) -> u8 { return match c { Color.Red => 0, Color.Red => 1, _ => 2 }; }"
    );

    EXPECT_TRUE(checked.codes().empty());
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-UNREACHABLE-ARM"}));
}

TEST(Match, ArmAfterFullCoverageWarns) {
    const Checked checked(
        "fn f(b: bool) -> u8 { return match b { true => 1, false => 2, _ => 3 }; }"
    );

    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-UNREACHABLE-ARM"}));
}

TEST(Match, ReachableArmsDoNotWarn) {
    const Checked checked(
        colors() +
        "fn f(c: Color) -> u8 { return match c { Color.Red => 0, Color.Green => 1, Color.Blue => 2 "
        "}; }"
    );

    expect_ok(checked);
    EXPECT_TRUE(checked.warnings().empty());
}

TEST(Match, GuardedArmDoesNotMakeLaterArmUnreachable) {
    const Checked checked(
        colors() +
        "fn f(c: Color, k: bool) -> u8 { return match c { Color.Red if k => 0, _ => 1 }; }"
    );

    expect_ok(checked);
    EXPECT_TRUE(checked.warnings().empty());
}

TEST(Match, ArmTypesMustAgree) {
    expect_errors(
        colors() + "fn f(c: Color) { let x = match c { Color.Red => 1, _ => true }; }",
        {"E-TYPE-MISMATCH"}
    );
}

TEST(Match, ArmsJoinToACommonType) {
    const Checked checked(
        colors() + "fn f(c: Color) { let x = match c { Color.Red => 1u8, _ => 2 }; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "u8");
}

TEST(Match, DivergingArmsAdoptTheOtherType) {
    expect_ok(
        colors() +
        "fn f(c: Color) -> u8 { let x = match c { Color.Red => 1, _ => return 0 }; return x; }"
    );
}

TEST(Match, GuardsMustBeBool) {
    expect_errors(
        colors() + "fn f(c: Color) -> u8 { return match c { Color.Red if 1 => 0, _ => 1 }; }",
        {"E-TYPE-MISMATCH"}
    );
}

TEST(Match, LiteralPatternTypeMustMatch) {
    expect_errors(
        "fn f(n: i32) -> u8 { return match n { true => 1, _ => 0 }; }",
        {"E-TYPE-MISMATCH"}
    );
    expect_errors(
        "fn f(n: u8) -> u8 { return match n { 300 => 1, _ => 0 }; }",
        {"E-TYPE-LITERAL-RANGE"}
    );
}

TEST(Match, VariantOfTheWrongEnum) {
    expect_errors(
        colors() + shapes() +
            "fn f(c: Color) -> u8 { return match c { Shape.Empty => 0, _ => 1 }; }",
        {"E-TYPE-MISMATCH"}
    );
}

TEST(Match, PatternBindingTypes) {
    const Checked checked(
        shapes() +
        "fn f(s: Shape) { match s { Shape.Circle(r) => { let a = r; }, "
        "Shape.Rect { w, h } => { let b = w; let c = h; }, _ => { } } }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("r"), "f32");
    EXPECT_EQ(checked.name_type("w"), "f32");
    EXPECT_EQ(checked.name_type("h"), "f32");
}

TEST(Match, TuplePatternArity) {
    expect_errors(
        shapes() + "fn f(s: Shape) { match s { Shape.Circle(a, b) => { }, _ => { } } }",
        {"E-TYPE-PATTERN"}
    );
    expect_errors(
        shapes() + "fn f(s: Shape) { match s { Shape.Empty(a) => { }, _ => { } } }",
        {"E-TYPE-PATTERN"}
    );
}

TEST(Match, StructPatternFields) {
    expect_errors(
        shapes() + "fn f(s: Shape) { match s { Shape.Rect { w, z } => { }, _ => { } } }",
        {"E-TYPE-UNKNOWN-FIELD", "E-TYPE-MISSING-FIELD"}
    );
    expect_errors(
        shapes() + "fn f(s: Shape) { match s { Shape.Rect { w } => { }, _ => { } } }",
        {"E-TYPE-MISSING-FIELD"}
    );
    expect_ok(shapes() + "fn f(s: Shape) { match s { Shape.Rect { w, .. } => { }, _ => { } } }");
}

TEST(Match, StructPatternsOnStructs) {
    expect_ok(
        "struct P { x: i32; y: i32; }\n"
        "fn f(p: P) -> i32 { return match p { P { x, y } => x + y }; }"
    );
}

TEST(Match, OrPatternBindingsMustAgree) {
    expect_ok("fn f(o: Option<u8>) { match o { Some(v) | Some(v) => { }, None => { } } }");
}

TEST(Match, LetPatterns) {
    expect_ok("struct P { x: i32; y: i32; }\nfn f(p: P) { let P { x, y } = p; let z = x + y; }");
}

TEST(Match, ReferenceBindingsBorrowTheMatchedPlace) {
    const Checked checked(
        "fn f(o: &Option<u8>) -> Option<&u8> {\n"
        "    return match o { Some(&v) => Some(v), None => None };\n"
        "}"
    );

    expect_ok(checked);
}

TEST(Match, MutableReferenceBindingsBorrowTheMatchedPlace) {
    expect_ok(
        "fn f(o: &mut Option<u8>) -> Option<&mut u8> {\n"
        "    return match o { Some(&mut v) => Some(v), None => None };\n"
        "}"
    );
}

TEST(Match, ReferenceBindingsInStructPatterns) {
    expect_ok(
        "struct P { x: i32; y: i32; }\n"
        "fn f(p: &P) -> &i32 { return match p { P { x: &v, .. } => v }; }"
    );
}

TEST(Match, DefaultBindingThroughOptionReferenceBorrowsPayload) {
    const Checked checked(
        "struct Name { size: usize; }\n"
        "enum Value { Text(Name), Number(i64) }\n"
        "fn length_of(value: Option<&Value>) -> usize {\n"
        "    return match value {\n"
        "        Some(Value.Text(name)) => name.size,\n"
        "        _ => 0,\n"
        "    };\n"
        "}"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.name_type("name"), "&Name");
}

TEST(Match, DefaultBindingThroughMutableOptionReferenceBorrowsMutably) {
    const Checked checked(
        "struct Name { size: usize; }\n"
        "enum Value { Text(Name), Number(i64) }\n"
        "fn clear(value: Option<&mut Value>) {\n"
        "    match value {\n"
        "        Some(Value.Text(name)) => { name.size = 0; },\n"
        "        _ => {},\n"
        "    }\n"
        "}"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.name_type("name"), "&mut Name");
}

TEST(Match, DefaultBindingThroughStructReferenceBorrowsShorthandFields) {
    const Checked checked(
        "struct P { x: i32; y: i32; }\n"
        "fn read(p: &P) -> i32 { return match p { P { x, y } => *x + *y }; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.name_type("x"), "&i32");
    EXPECT_EQ(checked.name_type("y"), "&i32");
}

}
