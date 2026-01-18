#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "resolve_fixture.hpp"

namespace mosaic::sema {

namespace {

constexpr std::string_view unknown = "E-RESOLVE-UNKNOWN-MODULE";
constexpr std::string_view cycle = "E-RESOLVE-CYCLE";

Source file(std::string path, std::string text) {
    return Source{.path = std::move(path), .text = std::move(text)};
}

}

TEST(Imports, BindTheLastSegmentAsModuleAlias) {
    const Workspace workspace({
        file("math.mos", "module util.math;\npub fn sqrt() {}\n"),
        file("app.mos", "module app;\nimport util.math;\nfn f() { math.sqrt(); }\n"),
    });

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.expr("math", 0, 1), "module util.math");
    EXPECT_EQ(workspace.member("sqrt", 0, 1), "function sqrt");
}

TEST(Imports, DoNotBindEveryExportedName) {
    const Workspace workspace({
        file("math.mos", "module util.math;\npub fn sqrt() {}\n"),
        file("app.mos", "module app;\nimport util.math;\nfn f() { sqrt(); }\n"),
    });

    EXPECT_EQ(workspace.codes(), errors({"E-RESOLVE-UNRESOLVED"}));
}

TEST(Imports, AliasReplacesTheDefaultName) {
    const Workspace workspace({
        file("math.mos", "module util.math;\npub fn sqrt() {}\n"),
        file("app.mos", "module app;\nimport util.math as m;\nfn f() { m.sqrt(); math.sqrt(); }\n"),
    });

    EXPECT_EQ(workspace.codes(), errors({"E-RESOLVE-UNRESOLVED"}));
    EXPECT_EQ(workspace.expr("m", 0, 1), "module util.math");
}

TEST(Imports, ImportsAreScopedToTheirFile) {
    const Workspace workspace({
        file("math.mos", "module util;\npub fn sqrt() {}\n"),
        file("a.mos", "module app;\nimport util;\npub fn f() { util.sqrt(); }\n"),
        file("b.mos", "module app;\nfn g() { util.sqrt(); }\n"),
    });

    EXPECT_EQ(workspace.codes(), errors({"E-RESOLVE-UNRESOLVED"}));
    EXPECT_EQ(workspace.diagnostics.all()[0].file, workspace.ids[2]);
}

TEST(Imports, PublishedImportsReExportPublicNames) {
    const Workspace workspace({
        file("util.mos", "module util;\npub fn make() {}\nfn hidden() {}\n"),
        file("facade.mos", "module facade;\npub import util;\n"),
        file("app.mos", "module app;\nimport facade;\nfn f() { facade.make(); }\n"),
    });

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.member("make", 0, 2), "function make");
}

TEST(Imports, PublishedImportsDoNotReExportPrivateNames) {
    const Workspace workspace({
        file("util.mos", "module util;\nfn hidden() {}\n"),
        file("facade.mos", "module facade;\npub import util;\n"),
        file("app.mos", "module app;\nimport facade;\nfn f() { facade.hidden(); }\n"),
    });

    EXPECT_EQ(workspace.codes(), errors({"E-RESOLVE-UNRESOLVED"}));
}

TEST(Imports, QualifiedTypePaths) {
    const Workspace workspace({
        file("geo.mos", "module geo;\npub struct Vec2 { x: f32; }\n"),
        file("app.mos", "module app;\nimport geo;\nfn f(v: geo.Vec2) -> geo.Vec2 { return v; }\n"),
    });

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.type("geo", 0, 1), "struct Vec2");
    EXPECT_EQ(workspace.type("geo", 1, 1), "struct Vec2");
}

TEST(Imports, UnknownModuleSuggestsKnownOne) {
    const Workspace workspace({
        file("math.mos", "module util.math;\n"),
        file("app.mos", "module app;\nimport util.mth;\n"),
    });

    EXPECT_EQ(workspace.codes(), errors({unknown}));
    EXPECT_NE(workspace.messages()[0].find("did you mean `util.math`"), std::string::npos);
}

TEST(Imports, UnknownModuleWithoutCandidate) {
    const Workspace workspace("import std.net.sockets;\n");

    EXPECT_EQ(workspace.codes(), errors({unknown}));
    EXPECT_EQ(workspace.messages()[0].find("did you mean"), std::string::npos);
}

TEST(Imports, CNamespaceIsOpaque) {
    const Workspace workspace(
        "import c \"vendor/sqlite3.h\" as sqlite;\n"
        "fn f(db: raw<sqlite.sqlite3>) { sqlite.sqlite3_close(db); let ok = sqlite.SQLITE_OK; }\n"
    );

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.expr("sqlite"), "c sqlite");
    EXPECT_EQ(workspace.member("sqlite3_close"), "cmember sqlite3_close");
    EXPECT_EQ(workspace.member("SQLITE_OK"), "cmember SQLITE_OK");
    EXPECT_EQ(workspace.type("sqlite"), "cmember sqlite3");
}

TEST(Imports, CImportNeedsAName) {
    const Workspace workspace("import c \"vendor/sqlite3.h\";\n");

    EXPECT_EQ(workspace.codes(), errors({"E-RESOLVE-C-ALIAS"}));
}

TEST(Imports, TwoModuleCycle) {
    const Workspace workspace({
        file("a.mos", "module a;\nimport b;\n"),
        file("b.mos", "module b;\nimport a;\n"),
    });

    EXPECT_EQ(workspace.codes(), errors({cycle}));
    EXPECT_NE(workspace.messages()[0].find("a -> b -> a"), std::string::npos);
}

TEST(Imports, ThreeModuleCycleNamesTheRoute) {
    const Workspace workspace({
        file("a.mos", "module a;\nimport b;\n"),
        file("b.mos", "module b;\nimport c;\n"),
        file("c.mos", "module c;\nimport a;\n"),
    });

    EXPECT_EQ(workspace.codes(), errors({cycle}));
    EXPECT_NE(workspace.messages()[0].find("a -> b -> c -> a"), std::string::npos);
}

TEST(Imports, CycleReportExcludesTheTailLeadingIn) {
    const Workspace workspace({
        file("r.mos", "module r;\nimport a;\n"),
        file("a.mos", "module a;\nimport b;\n"),
        file("b.mos", "module b;\nimport a;\n"),
    });

    EXPECT_EQ(workspace.codes(), errors({cycle}));
    EXPECT_NE(workspace.messages()[0].find("a -> b -> a"), std::string::npos);
    EXPECT_EQ(workspace.messages()[0].find("r -> "), std::string::npos);
}

TEST(Imports, ModuleImportingItselfIsACycle) {
    const Workspace workspace({
        file("a.mos", "module a;\nimport a;\n"),
    });

    EXPECT_EQ(workspace.codes(), errors({cycle}));
    EXPECT_NE(workspace.messages()[0].find("a -> a"), std::string::npos);
}

TEST(Imports, DiamondIsNotACycle) {
    const Workspace workspace({
        file("top.mos", "module top;\nimport left;\nimport right;\n"),
        file("left.mos", "module left;\nimport base;\n"),
        file("right.mos", "module right;\nimport base;\n"),
        file("base.mos", "module base;\n"),
    });

    EXPECT_TRUE(workspace.clean());
}

TEST(Imports, RecursionInsideOneModuleIsLegal) {
    const Workspace workspace({
        file("a.mos", "module m;\npub fn f() { g(); }\n"),
        file("b.mos", "module m;\nfn g() { f(); }\n"),
    });

    EXPECT_TRUE(workspace.clean());
}

TEST(Imports, AliasConflictsWithItem) {
    const Workspace workspace({
        file("util.mos", "module util;\n"),
        file("app.mos", "module app;\nimport util;\nfn util() {}\n"),
    });

    EXPECT_EQ(workspace.codes(), errors({"E-RESOLVE-DUPLICATE"}));
    EXPECT_EQ(workspace.notes(), 1U);
}

TEST(Imports, TwoImportsWithOneName) {
    const Workspace workspace({
        file("a.mos", "module x.util;\n"),
        file("b.mos", "module y.util;\n"),
        file("app.mos", "module app;\nimport x.util;\nimport y.util;\n"),
    });

    EXPECT_EQ(workspace.codes(), errors({"E-RESOLVE-DUPLICATE"}));
}

}
