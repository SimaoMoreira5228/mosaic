#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "resolve_fixture.hpp"

namespace mosaic::sema {

namespace {

constexpr std::string_view unresolved = "E-RESOLVE-UNRESOLVED";

}

TEST(Names, ParametersAndLocalsResolveToLocals) {
    const Workspace workspace("fn f(a: i32) -> i32 { let b = a; return b; }\n");

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.expr("a"), "local");
    EXPECT_EQ(workspace.expr("b"), "local");

    const auto locals = workspace.unit().locals_of(workspace.top_item());
    ASSERT_EQ(locals.size(), 2U);
    EXPECT_EQ(locals[0].kind, LocalKind::Param);
    EXPECT_EQ(locals[1].kind, LocalKind::Binding);
}

TEST(Names, ShadowingPicksTheLatestBinding) {
    const Workspace workspace("fn f() -> i32 { let x = 1; let x = x + 1; return x; }\n");
    const front::ItemId owner = workspace.top_item();

    EXPECT_TRUE(workspace.clean());

    const Resolution& initializer = workspace.unit().of(workspace.name_expr("x", 0));
    const Resolution& returned = workspace.unit().of(workspace.name_expr("x", 1));

    EXPECT_NE(initializer.id, returned.id);
    EXPECT_LT(workspace.local_offset(initializer, owner), workspace.local_offset(returned, owner));
}

TEST(Names, ShadowingInNestedBlockEndsWithTheBlock) {
    const Workspace workspace("fn f() -> i32 { let x = 1; { let x = 2; x; } return x; }\n");
    const front::ItemId owner = workspace.top_item();

    EXPECT_TRUE(workspace.clean());

    const Resolution& inner = workspace.unit().of(workspace.name_expr("x", 0));
    const Resolution& outer = workspace.unit().of(workspace.name_expr("x", 1));

    EXPECT_GT(workspace.local_offset(inner, owner), workspace.local_offset(outer, owner));
}

TEST(Names, ParameterIsShadowedByLet) {
    const Workspace workspace("fn f(x: i32) -> i32 { let x = x * 2; return x; }\n");
    const front::ItemId owner = workspace.top_item();

    const Resolution& argument = workspace.unit().of(workspace.name_expr("x", 0));
    const Resolution& result = workspace.unit().of(workspace.name_expr("x", 1));

    EXPECT_EQ(workspace.unit().locals_of(owner)[argument.id].kind, LocalKind::Param);
    EXPECT_EQ(workspace.unit().locals_of(owner)[result.id].kind, LocalKind::Binding);
}

TEST(Names, BindingsDoNotEscapeTheirBlock) {
    const Workspace workspace("fn f() { { let y = 1; } y; }\n");

    EXPECT_EQ(workspace.codes(), errors({unresolved}));
}

TEST(Names, LetDoesNotSeeItself) {
    const Workspace workspace("fn f() { let z = z; }\n");

    EXPECT_EQ(workspace.codes(), errors({unresolved}));
}

TEST(Names, VarBindingsAreMutable) {
    const Workspace workspace("fn f() { var total = 0; let fixed = 1; let mut m = 2; }\n");

    const auto locals = workspace.unit().locals_of(workspace.top_item());
    ASSERT_GE(locals.size(), 2U);
    EXPECT_TRUE(locals[0].is_mut);
    EXPECT_FALSE(locals[1].is_mut);
}

TEST(Names, DuplicateParameter) {
    const Workspace workspace("fn f(a: i32, a: i32) {}\n");

    EXPECT_EQ(workspace.codes(), errors({"E-RESOLVE-DUPLICATE"}));
    EXPECT_EQ(workspace.notes(), 1U);
}

TEST(Names, ForVariableScopesToTheLoop) {
    const Workspace workspace("fn f(xs: slice<i32>) { for x in xs { x; } x; }\n");

    EXPECT_EQ(workspace.codes(), errors({unresolved}));
    EXPECT_EQ(workspace.expr("x", 0), "local");
    EXPECT_EQ(workspace.expr("x", 1), "unresolved");
}

TEST(Names, ClosureParametersAreLocals) {
    const Workspace workspace(
        "fn f(xs: slice<i32>) { fold(xs, 0) { acc, x => acc + x }; }\n"
        "fn fold(a: i32, b: i32) {}\n"
    );

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.expr("acc"), "local");
    EXPECT_EQ(workspace.expr("x"), "local");
    EXPECT_EQ(workspace.expr("fold"), "function fold");
}

TEST(Names, ImplicitItInSingleArgumentBlocks) {
    const Workspace workspace("fn f(xs: slice<i32>) { xs.filter() { it > 0 }; }\n");

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.expr("it"), "local");

    const auto locals = workspace.unit().locals_of(workspace.top_item());
    EXPECT_EQ(locals.back().kind, LocalKind::ImplicitIt);
}

TEST(Names, ItIsNotVisibleOutsideBlocks) {
    const Workspace workspace("fn f() { it; }\n");

    EXPECT_EQ(workspace.codes(), errors({unresolved}));
}

TEST(Names, ExplicitClosureParametersDoNotBindIt) {
    const Workspace workspace(
        "fn f(xs: slice<i32>) { each(xs) { a => it; }; }\n"
        "fn each(a: i32) {}\n"
    );

    EXPECT_EQ(workspace.codes(), errors({unresolved}));
}

TEST(Names, UnresolvedNameSuggestsClosestLocal) {
    const Workspace workspace("fn f() { let count = 1; return cont; }\n");

    EXPECT_EQ(workspace.codes(), errors({unresolved}));
    EXPECT_NE(workspace.messages()[0].find("`cont`"), std::string::npos);
    EXPECT_NE(workspace.messages()[0].find("did you mean `count`"), std::string::npos);
}

TEST(Names, UnresolvedNameSuggestsItems) {
    const Workspace workspace("fn compute() {}\nfn f() { compue(); }\n");

    EXPECT_NE(workspace.messages()[0].find("did you mean `compute`"), std::string::npos);
}

TEST(Names, UnresolvedTypeSuggestsBuiltins) {
    const Workspace workspace("fn f(x: usiz) {}\n");

    EXPECT_EQ(workspace.codes(), errors({unresolved}));
    EXPECT_NE(workspace.messages()[0].find("did you mean `usize`"), std::string::npos);
}

TEST(Names, NoSuggestionWhenNothingIsClose) {
    const Workspace workspace("fn f() { zzzzzz; }\n");

    EXPECT_EQ(workspace.codes(), errors({unresolved}));
    EXPECT_EQ(workspace.messages()[0].find("did you mean"), std::string::npos);
}

TEST(Names, BuiltinTypesResolve) {
    const Workspace workspace(
        "enum E { A }\n"
        "fn f(a: i32, b: usize, c: string_view, d: Option<i32>) -> Result<void, E> {}\n"
    );

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.type("i32"), "builtin i32");
    EXPECT_EQ(workspace.type("usize"), "builtin usize");
    EXPECT_EQ(workspace.type("string_view"), "builtin string_view");
    EXPECT_EQ(workspace.type("Option"), "builtin Option");
    EXPECT_EQ(workspace.type("Result"), "builtin Result");
    EXPECT_EQ(workspace.type("E"), "enum E");
}

TEST(Names, ItemsShadowTheBuiltinPrelude) {
    const Workspace workspace("struct Option { v: i32; }\nfn f(o: Option) {}\n");

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.type("Option"), "struct Option");
}

TEST(Names, GenericParametersResolveInSignaturesAndBounds) {
    const Workspace workspace("fn id<T: Ordered>(x: T, y: T) -> T { return x; }\n");

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.type("T", 0), "generic");
    EXPECT_EQ(workspace.type("T", 2), "generic");
    EXPECT_EQ(workspace.type("Ordered"), "builtin Ordered");
}

TEST(Names, GenericParametersDoNotLeakOut) {
    const Workspace workspace("fn a<T>(x: T) {}\nfn b(y: T) {}\n");

    EXPECT_EQ(workspace.codes(), errors({unresolved}));
}

TEST(Names, StructGenericsAreVisibleInMethods) {
    const Workspace workspace("struct Box<T> { v: T; fn get(&self) -> T { return v; } }\n");

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.type("T", 0), "generic");
    EXPECT_EQ(workspace.type("T", 1), "generic");
}

TEST(Names, FieldsAreInScopeInMethods) {
    const Workspace workspace(
        "struct Counter {\n"
        "    value: u64;\n"
        "    pub fn get(&self) -> u64 { return value; }\n"
        "}\n"
    );

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.expr("value"), "field");
}

TEST(Names, ParametersShadowFields) {
    const Workspace workspace("struct S { n: i32; fn set(&mut self, n: i32) { n; } }\n");

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.expr("n"), "local");
}

TEST(Names, StaticFunctionsDoNotSeeFields) {
    const Workspace workspace("struct S { n: i32; static fn make() -> i32 { return n; } }\n");

    EXPECT_EQ(workspace.codes(), errors({unresolved}));
}

TEST(Names, ExtensionsSeeTheFieldsOfTheirStruct) {
    const Workspace workspace(
        "struct S { n: i32; }\n"
        "extend S { fn get(&self) -> i32 { return n; } }\n"
    );

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.expr("n"), "field");
}

TEST(Names, ReceiverIsASelfLocal) {
    const Workspace workspace("struct S { fn me(&self) { self; } }\n");

    EXPECT_TRUE(workspace.clean());
    const front::ExprId self_expr{0};
    EXPECT_EQ(workspace.show(workspace.unit().of(self_expr)), "local");
}

TEST(Names, SelfValueNeedsAReceiver) {
    const Workspace workspace(
        "fn free() { self; }\n"
        "struct S { static fn make() { self; } }\n"
    );

    EXPECT_EQ(workspace.codes(), errors({unresolved, unresolved}));
}

TEST(Names, SelfTypeInsideTypes) {
    const Workspace workspace(
        "struct S { fn dup(&self) -> Self { return self; } }\n"
        "fn f() -> Self {}\n"
    );

    EXPECT_EQ(workspace.codes(), errors({unresolved}));
    EXPECT_EQ(workspace.type("Self", 0), "self");
}

TEST(Names, ValueUsedAsTypeIsWrongKind) {
    const Workspace workspace("fn helper() {}\nfn f(x: helper) {}\n");

    EXPECT_EQ(workspace.codes(), errors({"E-RESOLVE-WRONG-KIND"}));
}

TEST(Names, StructLiteralFieldsAndShorthand) {
    const Workspace workspace(
        "struct P { x: i32; y: i32; }\n"
        "fn f() { let x = 1; let y = 2; let p = P { x, y: y + 1 }; }\n"
    );

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.expr("P"), "struct P");
    EXPECT_EQ(workspace.expr("y"), "local");

    const front::Ast& tree = workspace.ast();
    const auto* let = std::get_if<front::LetStmt>(&tree.stmts[front::StmtId{2}].data);
    ASSERT_NE(let, nullptr);
    const auto* literal = std::get_if<front::StructLiteralExpr>(&tree.exprs[let->init].data);
    ASSERT_NE(literal, nullptr);
    EXPECT_EQ(workspace.unit().field_inits[literal->fields.start].kind, ResKind::Local);
}

TEST(Names, StructLiteralOfUnknownTypeIsUnresolved) {
    const Workspace workspace("fn f() { let p = Missing { x: 1 }; }\n");

    EXPECT_EQ(workspace.codes(), errors({unresolved}));
}

TEST(Names, BuiltinConstructorsAndFunctions) {
    const Workspace workspace(
        "fn f(x: i32) -> Result<i32, i32> { let y = move(x); return Ok(y); }\n"
    );

    EXPECT_TRUE(workspace.clean());
    EXPECT_EQ(workspace.expr("Ok"), "builtin Ok");
    EXPECT_EQ(workspace.expr("move"), "builtin move");
}

TEST(Names, DeferAndLoopBodiesAreResolved) {
    const Workspace workspace("fn f() { defer { missing_a(); } loop { missing_b(); } }\n");

    EXPECT_EQ(workspace.codes(), errors({unresolved, unresolved}));
}

TEST(Names, TestItemsAndConstantsHaveBodies) {
    const Workspace workspace(
        "const K: i32 = missing_c;\n"
        "test \"t\" { let a = 1; a; missing_d; }\n"
    );

    EXPECT_EQ(workspace.codes(), errors({unresolved, unresolved}));
    EXPECT_EQ(workspace.unit().locals_of(workspace.top_item(1)).size(), 1U);
}

TEST(Names, AttributeArgumentsAreNotResolved) {
    const Workspace workspace("@repr(C)\nstruct S { x: i32; }\n");

    EXPECT_TRUE(workspace.clean());
}

TEST(Names, DeepNestingIsReportedNotCrashed) {
    std::string source = "fn f() { let x = 1";
    for (int i = 0; i < 3000; ++i) {
        source += " + 1";
    }
    source += "; }\n";

    const Workspace workspace(source);

    EXPECT_EQ(workspace.codes(), errors({"E-RESOLVE-DEPTH"}));
}

}
