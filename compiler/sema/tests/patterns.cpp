#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "resolve_fixture.hpp"

namespace mosaic::sema {

namespace {

constexpr std::string_view unresolved = "E-RESOLVE-UNRESOLVED";

std::string shapes() {
    return "enum Shape { Circle(f32), Rect { w: f32, h: f32 }, Empty }\n";
}

}

TEST(Patterns, TupleVariantPatternBindsPayload) {
    const Workspace workspace(
        shapes() + "fn f(s: Shape) -> f32 { return match s { Shape.Circle(r) => r, _ => 0.0 }; }\n"
    );

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(
        workspace.show(workspace.unit().of(workspace.variant_pattern())),
        "enum variant Circle"
    );
    EXPECT_EQ(workspace.show(workspace.unit().of(workspace.binding("r"))), "local");
    EXPECT_EQ(workspace.expr("r"), "local");
}

TEST(Patterns, StructVariantShorthandBindsFields) {
    const Workspace workspace(
        shapes() +
        "fn f(s: Shape) -> f32 { return match s { Shape.Rect { w, h } => w * h, _ => 0.0 }; }\n"
    );

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(
        workspace.show(workspace.unit().of(workspace.variant_pattern())),
        "enum variant Rect"
    );
    EXPECT_EQ(workspace.expr("w"), "local");
    EXPECT_EQ(workspace.expr("h"), "local");

    const auto& bound = workspace.unit().field_patterns;
    ASSERT_GE(bound.size(), 2U);
    EXPECT_EQ(bound[0].kind, ResKind::Local);
    EXPECT_EQ(bound[1].kind, ResKind::Local);
    EXPECT_NE(bound[0].id, bound[1].id);
}

TEST(Patterns, StructPatternWithExplicitSubpattern) {
    const Workspace workspace(
        shapes() +
        "fn f(s: Shape) -> f32 { return match s { Shape.Rect { w: a, .. } => a, _ => 0.0 }; }\n"
    );

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.expr("a"), "local");
}

TEST(Patterns, UnitVariantPath) {
    const Workspace workspace(
        shapes() + "fn f(s: Shape) -> i32 { return match s { Shape.Empty => 1, _ => 0 }; }\n"
    );

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(
        workspace.show(workspace.unit().of(workspace.variant_pattern())),
        "enum variant Empty"
    );
}

TEST(Patterns, BuiltinOptionAndResultVariants) {
    const Workspace workspace(
        "fn f(o: Option<i32>) -> i32 {\n"
        "    return match o { Some(v) => v, None => 0 };\n"
        "}\n"
        "fn g(r: Result<i32, i32>) -> i32 {\n"
        "    return match r { Ok(v) => v, Err(e) => e };\n"
        "}\n"
    );

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.show(workspace.unit().of(workspace.variant_pattern(0))), "builtin Some");
    EXPECT_EQ(workspace.show(workspace.unit().of(workspace.binding("None"))), "builtin None");
    EXPECT_EQ(workspace.show(workspace.unit().of(workspace.variant_pattern(1))), "builtin Ok");
}

TEST(Patterns, ArmBindingsDoNotLeak) {
    const Workspace workspace(
        shapes() + "fn f(s: Shape) { match s { Shape.Circle(r) => r, _ => r }; }\n"
    );

    EXPECT_EQ(workspace.codes(), errors({unresolved}));
    EXPECT_EQ(workspace.expr("r", 0), "local");
    EXPECT_EQ(workspace.expr("r", 1), "unresolved");
}

TEST(Patterns, GuardsSeeTheArmBindings) {
    const Workspace workspace(
        shapes() + "fn f(s: Shape) { match s { Shape.Circle(r) if r > 1.0 => r, _ => 0.0 }; }\n"
    );

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.expr("r", 0), "local");
}

TEST(Patterns, OrPatternAlternativesShareOneBinding) {
    const Workspace workspace(
        "enum E { A(i32), B(i32) }\n"
        "fn f(e: E) -> i32 { return match e { E.A(x) | E.B(x) => x }; }\n"
    );

    EXPECT_TRUE(workspace.clean());

    const front::ItemId owner = workspace.top_item(1);
    EXPECT_EQ(workspace.unit().locals_of(owner).size(), 2U);

    const Resolution first = workspace.unit().of(workspace.binding("x", 0));
    const Resolution second = workspace.unit().of(workspace.binding("x", 1));
    EXPECT_EQ(first, second);
}

TEST(Patterns, IfLetBindingIsScopedToTheThenBranch) {
    const Workspace workspace(
        "fn f(o: Option<i32>) -> i32 { return if let Some(v) = o { v } else { v }; }\n"
    );

    EXPECT_EQ(workspace.codes(), errors({unresolved}));
    EXPECT_EQ(workspace.expr("v", 0), "local");
    EXPECT_EQ(workspace.expr("v", 1), "unresolved");
}

TEST(Patterns, WhileLetBindsPerIteration) {
    const Workspace workspace("fn f(o: Option<i32>) { while let Some(v) = o { v; } v; }\n");

    EXPECT_EQ(workspace.codes(), errors({unresolved}));
}

TEST(Patterns, MisspelledEnumSuggestsClosest) {
    const Workspace workspace(
        shapes() + "fn f(s: Shape) { match s { Shpe.Circle(r) => r, _ => 0.0 }; }\n"
    );

    EXPECT_EQ(workspace.codes(), errors({unresolved}));
    EXPECT_NE(workspace.messages()[0].find("did you mean `Shape`"), std::string::npos);
}

TEST(Patterns, MissingVariantInKnownEnum) {
    const Workspace workspace(
        shapes() + "fn f(s: Shape) { match s { Shape.Circl(r) => r, _ => 0.0 }; }\n"
    );

    EXPECT_EQ(workspace.codes(), errors({unresolved}));
    EXPECT_NE(workspace.messages()[0].find("did you mean `Circle`"), std::string::npos);
}

TEST(Patterns, FunctionIsNotAVariant) {
    const Workspace workspace(
        "fn helper() {}\n"
        "fn f(s: i32) { match s { helper(x) => x, _ => 0 }; }\n"
    );

    EXPECT_EQ(workspace.codes(), errors({"E-RESOLVE-WRONG-KIND"}));
}

TEST(Patterns, WildcardAndLiteralsBindNothing) {
    const Workspace workspace("fn f(n: i32) { match n { 0 => 1, -1 => 2, _ => 3 }; }\n");

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.unit().locals_of(workspace.top_item()).size(), 1U);
}

TEST(Patterns, PrivateVariantsFollowTheirEnum) {
    const Workspace workspace({
        Source{.path = "a.mos", .text = "module a;\nenum Hidden { X }\n"},
        Source{
            .path = "b.mos",
            .text = "module b;\nimport a;\nfn f(h: i32) { match h { a.Hidden.X => 1, _ => 0 }; }\n",
        },
    });

    EXPECT_EQ(workspace.codes(), errors({"E-RESOLVE-PRIVATE"}));
}

}
