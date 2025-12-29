#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "resolve_fixture.hpp"

namespace mosaic::sema {

namespace {

constexpr std::string_view duplicate = "E-RESOLVE-DUPLICATE";
constexpr std::string_view private_item = "E-RESOLVE-PRIVATE";

}

TEST(Items, DuplicateFunctionNamesFirstDefinition) {
    const Workspace workspace("fn run() {}\nfn run() {}\n");

    EXPECT_EQ(workspace.codes(), errors({duplicate}));
    EXPECT_EQ(workspace.notes(), 1U);
    EXPECT_NE(workspace.messages()[0].find("`run`"), std::string::npos);
}

TEST(Items, ItemsShareOneNamespace) {
    const Workspace workspace("struct Point { x: i32; }\nfn Point() {}\n");

    EXPECT_EQ(workspace.codes(), errors({duplicate}));
}

TEST(Items, DuplicateVariant) {
    const Workspace workspace("enum Color { Red, Green, Red }\n");

    EXPECT_EQ(workspace.codes(), errors({duplicate}));
    EXPECT_EQ(workspace.notes(), 1U);
}

TEST(Items, DuplicateMethodInStruct) {
    const Workspace workspace("struct S { fn a(&self) {} fn a(&self) {} }\n");

    EXPECT_EQ(workspace.codes(), errors({duplicate}));
}

TEST(Items, ExtensionMethodCollidesWithStructMethod) {
    const Workspace workspace(
        "struct S { fn a(&self) {} }\n"
        "extend S { fn a(&self) {} }\n"
    );

    EXPECT_EQ(workspace.codes(), errors({duplicate}));
    EXPECT_EQ(workspace.notes(), 1U);
}

TEST(Items, DuplicateField) {
    const Workspace workspace("struct S { a: i32; a: i32; }\n");

    EXPECT_EQ(workspace.codes(), errors({duplicate}));
}

TEST(Items, DistinctMethodsInDifferentTypesDoNotCollide) {
    const Workspace workspace(
        "struct A { fn go(&self) {} }\n"
        "struct B { fn go(&self) {} }\n"
    );

    EXPECT_TRUE(workspace.clean());
}

TEST(Items, DuplicateAcrossFilesOfOneModule) {
    const Workspace workspace({
        Source{.path = "a.mos", .text = "module m;\nfn f() {}\n"},
        Source{.path = "b.mos", .text = "module m;\nfn f() {}\n"},
    });

    EXPECT_EQ(workspace.codes(), errors({duplicate}));
    EXPECT_EQ(workspace.diagnostics.all()[0].file, workspace.ids[1]);
    EXPECT_EQ(workspace.diagnostics.all()[1].file, workspace.ids[0]);
}

TEST(Items, FilesOfOneModuleSeeEachOther) {
    const Workspace workspace({
        Source{.path = "a.mos", .text = "module m;\npub fn f() { g(); }\n"},
        Source{.path = "b.mos", .text = "module m;\nfn g() {}\n"},
    });

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.expr("g"), "function g");
    EXPECT_EQ(workspace.resolved.package.modules.size(), 1U);
}

TEST(Items, ImplicitModuleComesFromFileName) {
    const Workspace workspace({
        Source{.path = "lib/util.mos", .text = "pub fn helper() {}\n"},
        Source{
            .path = "app.mos",
            .text = "module app;\nimport util;\nfn main() { util.helper(); }\n"
        },
    });

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.member("helper", 0, 1), "function helper");
}

TEST(Items, PrivateFunctionFromOtherModule) {
    const Workspace workspace({
        Source{.path = "a.mos", .text = "module a;\nfn secret() {}\npub fn open() {}\n"},
        Source{
            .path = "b.mos",
            .text = "module b;\nimport a;\nfn main() { a.secret(); a.open(); }\n",
        },
    });

    EXPECT_EQ(workspace.codes(), errors({private_item}));
    EXPECT_NE(workspace.messages()[0].find("`secret`"), std::string::npos);
    EXPECT_EQ(workspace.member("secret", 0, 1), "function secret");
}

TEST(Items, PrivateTypeFromOtherModule) {
    const Workspace workspace({
        Source{.path = "a.mos", .text = "module a;\nstruct Hidden {}\npub struct Shown {}\n"},
        Source{
            .path = "b.mos",
            .text = "module b;\nimport a;\nfn f(x: a.Hidden, y: a.Shown) {}\n",
        },
    });

    EXPECT_EQ(workspace.codes(), errors({private_item}));
    EXPECT_EQ(workspace.type("a", 1, 1), "struct Shown");
}

TEST(Items, PrivateMethodFromOtherModule) {
    const Workspace workspace({
        Source{
            .path = "a.mos",
            .text = "module a;\npub struct S { fn hidden() {} pub fn open() {} }\n",
        },
        Source{
            .path = "b.mos",
            .text = "module b;\nimport a;\nfn f() { a.S.open(); a.S.hidden(); }\n",
        },
    });

    EXPECT_EQ(workspace.codes(), errors({private_item}));
    EXPECT_EQ(workspace.member("open", 0, 1), "method open");
}

TEST(Items, PrivateItemsAreVisibleInsideTheirModule) {
    const Workspace workspace(
        "struct S { fn hidden() {} }\n"
        "fn f() { S.hidden(); }\n"
    );

    EXPECT_TRUE(workspace.clean());
}

TEST(Items, ExtensionMethodsAreFoundThroughTheType) {
    const Workspace workspace(
        "struct Vec2 { x: f32; }\n"
        "extend Vec2 { static fn zero() -> Vec2 { return Vec2 { x: 0.0 }; } }\n"
        "fn f() { Vec2.zero(); }\n"
    );

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.member("zero"), "method zero");
}

TEST(Items, ExtensionOfUnknownTypeIsUnresolved) {
    const Workspace workspace("extend Missing { fn f(&self) {} }\n");

    EXPECT_EQ(workspace.codes(), errors({"E-RESOLVE-UNRESOLVED"}));
}

TEST(Items, EnumVariantsResolveThroughTheEnum) {
    const Workspace workspace(
        "enum Shape { Circle(f32), Unit }\n"
        "fn f() { Shape.Circle(1.0); let u = Shape.Unit; }\n"
    );

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.member("Circle"), "enum variant Circle");
    EXPECT_EQ(workspace.member("Unit"), "enum variant Unit");
    EXPECT_EQ(workspace.expr("Shape"), "enum Shape");
}

TEST(Items, MissingVariantSuggestsClosestName) {
    const Workspace workspace(
        "enum Shape { Circle(f32), Square }\n"
        "fn f() { Shape.Cirle(1.0); }\n"
    );

    EXPECT_EQ(workspace.codes(), errors({"E-RESOLVE-UNRESOLVED"}));
    EXPECT_NE(workspace.messages()[0].find("did you mean `Circle`"), std::string::npos);
}

TEST(Items, ConstantsAndTypeAliasesAreItems) {
    const Workspace workspace(
        "const LIMIT: usize = 4;\n"
        "distinct type Meters = f64;\n"
        "fn f(m: Meters) -> usize { return LIMIT; }\n"
    );

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.expr("LIMIT"), "constant LIMIT");
    EXPECT_EQ(workspace.type("Meters"), "type alias Meters");
}

TEST(Items, ArrayLengthResolvesConstants) {
    const Workspace workspace(
        "const N: usize = 4;\n"
        "struct Buf { data: u8[N]; }\n"
    );

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.expr("N"), "constant N");
}

}
