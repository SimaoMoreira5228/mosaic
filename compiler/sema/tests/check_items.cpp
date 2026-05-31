#include <gtest/gtest.h>

#include "check_fixture.hpp"

namespace mosaic::sema {

TEST(Functions, ReturnValueMustMatch) {
    expect_ok("fn f() -> i32 { return 1; }");
    expect_errors("fn f() -> i32 { return true; }", {"E-TYPE-MISMATCH"});
    expect_errors("fn f() -> bool { return 1; }", {"E-TYPE-MISMATCH"});
}

TEST(Functions, ReturnLiteralRange) {
    expect_errors("fn f() -> u8 { return 300; }", {"E-TYPE-LITERAL-RANGE"});
}

TEST(Functions, MissingReturnValue) {
    expect_errors("fn f() -> i32 { }", {"E-TYPE-MISMATCH"});
    expect_errors("fn f() -> i32 { let x = 1; }", {"E-TYPE-MISMATCH"});
}

TEST(Functions, BareReturnInVoidFunction) {
    expect_ok("fn f() { return; }");
    expect_errors("fn f() -> i32 { return; }", {"E-TYPE-MISMATCH"});
    expect_errors("fn f() { return 1; }", {"E-TYPE-MISMATCH"});
}

TEST(Functions, TailExpressionIsTheResult) {
    expect_ok("fn f() -> i32 { 1 }");
    expect_ok("fn f(a: i32) -> i32 { let b = a + 1; b * 2 }");
    expect_errors("fn f() -> i32 { true }", {"E-TYPE-MISMATCH"});
}

TEST(Functions, VoidFunctionRejectsValueTail) {
    expect_errors("fn f() { 1 }", {"E-TYPE-MISMATCH"});
}

TEST(Functions, DivergingBodyNeedsNoTail) {
    expect_ok("fn f() -> i32 { return 1; }");
    expect_ok("fn f() -> i32 { loop { } }");
    expect_ok("fn f() -> i32 { unreachable(); }");
}

TEST(Functions, ParametersAreTyped) {
    const Checked checked("fn f(a: u8, b: f32) { let x = a; let y = b; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "u8");
    EXPECT_EQ(checked.binding_type("y"), "f32");
}

TEST(Calls, ArityIsChecked) {
    const std::string program = "fn add(a: i32, b: i32) -> i32 { return a + b; }\n";

    expect_ok(program + "fn f() { let x = add(1, 2); }");
    expect_errors(program + "fn f() { let x = add(1); }", {"E-TYPE-ARITY"});
    expect_errors(program + "fn f() { let x = add(1, 2, 3); }", {"E-TYPE-ARITY"});
}

TEST(Calls, ArgumentTypesAreChecked) {
    const std::string program = "fn add(a: i32, b: i32) -> i32 { return a + b; }\n";

    expect_errors(program + "fn f() { let x = add(1, true); }", {"E-TYPE-MISMATCH"});
    expect_errors(program + "fn f(a: i64) { let x = add(a, 1); }", {"E-TYPE-MISMATCH"});
}

TEST(Calls, ResultTypeIsTheReturnType) {
    const Checked checked("fn two() -> u16 { return 2; }\nfn f() { let x = two(); }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "u16");
}

TEST(Calls, CallingNonFunctions) {
    expect_errors("fn f() { let a = 1; let b = a(); }", {"E-TYPE-NOT-CALLABLE"});
}

TEST(Calls, FunctionPointers) {
    const std::string program = "fn double(x: i32) -> i32 { return x * 2; }\n";

    expect_ok(program + "fn apply(f: fn(i32) -> i32, v: i32) -> i32 { return f(v); }");
    expect_ok(program + "fn f() { let g: fn(i32) -> i32 = double; let r = g(4); }");
    expect_errors(program + "fn f() { let g: fn(bool) -> i32 = double; }", {"E-TYPE-MISMATCH"});
}

TEST(Calls, MutableToSharedReferenceCoercion) {
    expect_ok("fn read(r: &i32) {}\nfn f(m: &mut i32) { read(m); }");
    expect_errors("fn write(r: &mut i32) {}\nfn f(m: &i32) { write(m); }", {"E-TYPE-MISMATCH"});
}

TEST(Calls, ArraysCoerceToSlices) {
    expect_ok("fn sum(s: slice<i32>) {}\nfn f() { let a = [1, 2]; sum(a); }");
    expect_ok("fn sum(s: slice<i32>) {}\nfn f() { let a = [1, 2]; sum(&a); }");
    expect_errors(
        "fn sum(s: slice<i32>) {}\nfn f() { let a = [true]; sum(a); }",
        {"E-TYPE-MISMATCH"}
    );
}

TEST(Calls, MutableSlicesCoerceToSlices) {
    expect_ok("fn sum(s: slice<u8>) {}\nfn f(s: slice_mut<u8>) { sum(s); }");
    expect_errors(
        "fn edit(s: slice_mut<u8>) {}\nfn f(s: slice<u8>) { edit(s); }",
        {"E-TYPE-MISMATCH"}
    );
}

TEST(Calls, BuiltinFunctions) {
    expect_ok(
        "fn f(a: i32) { assert(a > 0); let b = move(a); let l = src_line(); let n = src_file(); }"
    );
    expect_errors("fn f(a: i32) { assert(a); }", {"E-TYPE-MISMATCH"});
}

TEST(Calls, PrintShowsScalarsAndStrings) {
    expect_ok(
        "fn f(a: i32, b: f64, c: char, d: bool, e: string_view) { print(a, b, c, d, e); print(1); }"
    );
    expect_errors("struct S { x: i32; }\nfn f(s: S) { print(s); }", {"E-TYPE-MISMATCH"});
    expect_errors("fn f(a: &i32) { print(a); }", {"E-TYPE-MISMATCH"});
    expect_errors("fn f() { print(); }", {"E-TYPE-ARITY"});
}

TEST(Calls, ModuleFunctions) {
    const Checked checked({
        Source{.path = "math.mos", .text = "module std.math;\npub fn sqrt(x: f32) -> f32;\n"},
        Source{
            .path = "main.mos",
            .text = "module app;\nimport std.math;\nfn f(a: f32) { let r = math.sqrt(a); }\n",
        },
    });

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("r", 0, 1), "f32");
}

TEST(Calls, ModuleFunctionArgumentsAreChecked) {
    const Checked checked({
        Source{.path = "math.mos", .text = "module std.math;\npub fn sqrt(x: f32) -> f32;\n"},
        Source{
            .path = "main.mos",
            .text = "module app;\nimport std.math;\nfn f() { let r = math.sqrt(true); }\n",
        },
    });

    EXPECT_EQ(checked.codes(), errors({"E-TYPE-MISMATCH"}));
}

TEST(Structs, LiteralFieldsAreChecked) {
    const std::string program = "struct P { x: f32; y: f32; }\n";

    expect_ok(program + "fn f() { let p = P { x: 1.0, y: 2.0 }; }");
    expect_errors(program + "fn f() { let p = P { x: 1.0, y: true }; }", {"E-TYPE-MISMATCH"});
}

TEST(Structs, LiteralShorthand) {
    const std::string program = "struct P { x: f32; y: f32; }\n";

    expect_ok(program + "fn f(x: f32, y: f32) -> P { return P { x, y }; }");
    expect_errors(
        program + "fn f(x: f32, y: bool) -> P { return P { x, y }; }",
        {"E-TYPE-MISMATCH"}
    );
}

TEST(Structs, MissingAndUnknownFields) {
    const std::string program = "struct P { x: f32; y: f32; }\n";

    expect_errors(program + "fn f() { let p = P { x: 1.0 }; }", {"E-TYPE-MISSING-FIELD"});
    expect_errors(
        program + "fn f() { let p = P { x: 1.0, y: 2.0, z: 3.0 }; }",
        {"E-TYPE-UNKNOWN-FIELD"}
    );
    expect_errors(
        program + "fn f() { let p = P { x: 1.0, x: 2.0, y: 2.0 }; }",
        {"E-TYPE-DUPLICATE-FIELD"}
    );
}

TEST(Structs, FieldAccessTypes) {
    const Checked checked(
        "struct P { x: f32; n: u8; }\nfn f(p: P, r: &P) { let a = p.x; let b = r.n; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a"), "f32");
    EXPECT_EQ(checked.binding_type("b"), "u8");
}

TEST(Structs, UnknownFieldAccess) {
    expect_errors("struct P { x: f32; }\nfn f(p: P) { let a = p.z; }", {"E-TYPE-UNKNOWN-FIELD"});
    expect_errors("fn f(a: i32) { let b = a.z; }", {"E-TYPE-UNKNOWN-FIELD"});
}

TEST(Structs, UnknownFieldSuggestsClosestName) {
    const Checked checked("struct P { width: f32; }\nfn f(p: P) { let a = p.widt; }");

    ASSERT_EQ(checked.messages().size(), 1U);
    EXPECT_NE(checked.messages()[0].find("did you mean `width`"), std::string::npos);
}

TEST(Structs, NestedFieldAccess) {
    const Checked checked(
        "struct In { v: u16; }\nstruct Out { a: In; }\nfn f(o: Out) { let x = o.a.v; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "u16");
}

TEST(Structs, SelfTypeLiteral) {
    expect_ok("struct P { x: i32; fn make() -> Self { return Self { x: 1 }; } }");
}

TEST(Structs, ArrayFields) {
    expect_ok("struct B { data: u8[4]; }\nfn f(b: B) { let x = b.data[2]; }");
}

TEST(Methods, ReceiversAndReturnTypes) {
    const Checked checked(
        "pub struct Counter {\n"
        "    value: u64;\n"
        "    pub fn get(&self) -> u64 { return value; }\n"
        "    pub fn increment(&mut self) { value += 1; }\n"
        "    pub fn take(self) -> u64 { return value; }\n"
        "}\n"
        "fn f() { var c = Counter { value: 0 }; c.increment(); let a = c.get(); let b = c.take(); }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a"), "u64");
    EXPECT_EQ(checked.binding_type("b"), "u64");
}

TEST(Methods, ArgumentsAreChecked) {
    const std::string program = "struct V { x: f32; fn scale(&mut self, k: f32) { x *= k; } }\n";

    expect_ok(program + "fn f() { var v = V { x: 1.0 }; v.scale(2.0); }");
    expect_errors(program + "fn f() { var v = V { x: 1.0 }; v.scale(2); }", {"E-TYPE-MISMATCH"});
    expect_errors(program + "fn f() { var v = V { x: 1.0 }; v.scale(); }", {"E-TYPE-ARITY"});
}

TEST(Methods, UnknownMethodOnUserType) {
    expect_errors("struct S { fn a(&self) {} }\nfn f(s: S) { s.b(); }", {"E-TYPE-UNKNOWN-METHOD"});
}

TEST(Methods, UnknownMethodSuggestsClosestName) {
    const Checked checked("struct S { fn render(&self) {} }\nfn f(s: S) { s.rendr(); }");

    ASSERT_EQ(checked.messages().size(), 1U);
    EXPECT_NE(checked.messages()[0].find("did you mean `render`"), std::string::npos);
}

TEST(Methods, MethodsThroughReferences) {
    const std::string program = "struct S { fn a(&self) -> u8 { return 1; } }\n";

    expect_ok(program + "fn f(s: &S) { let x = s.a(); }");
    expect_ok(program + "fn f(s: &mut S) { let x = s.a(); }");
}

TEST(Methods, StaticFunctions) {
    const std::string program =
        "struct P { x: i32; static fn origin() -> P { return P { x: 0 }; } }\n";

    expect_ok(program + "fn f() { let p = P.origin(); }");
    expect_errors(program + "fn f(p: P) { p.origin(); }", {"E-TYPE-STATIC-CALL"});
}

TEST(Methods, StaticFunctionResultType) {
    const Checked checked(
        "struct P { x: i32; static fn origin() -> P { return P { x: 0 }; } }\n"
        "fn f() { let p = P.origin(); }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("p"), "P");
}

TEST(Methods, ConstructorsAsStaticFunctions) {
    expect_ok(
        "struct F { fd: i32; static fn open(p: string_view) -> F { return F { fd: 1 }; } }\n"
        "fn f() { let a = F.open(\"x\"); let b = a.fd; }"
    );
}

TEST(Methods, PrivateMethodsAcrossModules) {
    const Checked checked({
        Source{
            .path = "a.mos",
            .text = "module a;\npub struct S { fn hidden(&self) {} pub fn shown(&self) {} }\n",
        },
        Source{
            .path = "b.mos",
            .text = "module b;\nimport a;\nfn f(s: a.S) { s.shown(); s.hidden(); }\n",
        },
    });

    EXPECT_EQ(checked.codes(), errors({"E-TYPE-PRIVATE"}));
}

TEST(Methods, ExtensionMethods) {
    const std::string program =
        "struct V { x: f32; }\nextend V { fn doubled(&self) -> f32 { return x * 2.0; } }\n";

    expect_ok(program + "fn f(v: V) { let d = v.doubled(); }");
    expect_errors(program + "fn f(v: V) { let d: i32 = v.doubled(); }", {"E-TYPE-MISMATCH"});
}

TEST(Methods, ExtensionOnPrimitive) {
    expect_ok(
        "extend u32 { fn twice(&self) -> u32 { return *self + *self; } }\nfn f(a: u32) { let b = "
        "a.twice(); }"
    );
}

TEST(Methods, IntrinsicLength) {
    const Checked checked(
        "fn f(s: string_view, a: slice<u8>, b: u8[3]) { let x = s.len(); let y = a.len(); let z = "
        "b.len(); }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "usize");
    EXPECT_EQ(checked.binding_type("z"), "usize");
}

TEST(Methods, SliceLengthField) {
    const Checked checked("fn f(a: slice<u8>, b: u8[3]) { let x = a.length; let y = b.length; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "usize");
    EXPECT_EQ(checked.binding_type("y"), "usize");
}

TEST(Methods, UnknownMethodsOnBuiltinTypesAreErrors) {
    expect_errors(
        "fn f(a: f32, s: string_view, o: Option<i32>) { let b = a.sqrt(); let c = s.trim(); let d "
        "= o.unwrap(); }",
        {"E-TYPE-UNKNOWN-METHOD", "E-TYPE-UNKNOWN-METHOD", "E-TYPE-UNKNOWN-METHOD"}
    );
}

TEST(Methods, UnknownMethodWithBlockIsAnError) {
    expect_errors("fn f(xs: slice<i32>) { xs.filter() { it > 0 }; }", {"E-TYPE-UNKNOWN-METHOD"});
}

TEST(Methods, GenericExtendsAttachToBuiltinTypes) {
    const Checked checked(
        "extend<T> Option<T> { fn is_some(&self) -> bool { return true; } }\n"
        "extend<T> slice<T> { fn first(&self) -> Option<&T> { return None; } }\n"
        "fn f(o: Option<i32>, s: slice<u8>, a: u8[2]) {\n"
        "    let x = o.is_some();\n"
        "    let y = s.first();\n"
        "    let z = a.first();\n"
        "}"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "bool");
    EXPECT_EQ(checked.binding_type("y"), "Option<&u8>");
    EXPECT_EQ(checked.binding_type("z"), "Option<&u8>");
}

TEST(Methods, ExtendGenericsCarryBounds) {
    expect_errors(
        "struct Plain { n: i32; }\n"
        "extend<T: Eq> Option<T> { fn dup(&self) -> bool { return true; } }\n"
        "fn f(o: Option<Plain>) { let x = o.dup(); }",
        {"E-TYPE-BOUND"}
    );
}

TEST(Methods, NumericReceiversDefaultBeforeLookup) {
    const Checked checked(
        "extend i32 { fn twice(self) -> i32 { return self * 2; } }\n"
        "fn f() { let x = 4.twice(); }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "i32");
}

TEST(Enums, UnitVariants) {
    const Checked checked("enum Color { Red, Green }\nfn f() { let c = Color.Red; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("c"), "Color");
}

TEST(Enums, TupleVariants) {
    const std::string program = "enum Shape { Circle(f32), Rect(f32, f32) }\n";

    expect_ok(program + "fn f() { let a = Shape.Circle(1.0); let b = Shape.Rect(1.0, 2.0); }");
    expect_errors(program + "fn f() { let a = Shape.Circle(1); }", {"E-TYPE-MISMATCH"});
    expect_errors(program + "fn f() { let a = Shape.Rect(1.0); }", {"E-TYPE-ARITY"});
}

TEST(Enums, StructVariants) {
    const std::string program = "enum Shape { Rect { w: f32, h: f32 } }\n";

    expect_ok(program + "fn f() { let a = Shape.Rect { w: 1.0, h: 2.0 }; }");
    expect_errors(program + "fn f() { let a = Shape.Rect { w: 1.0 }; }", {"E-TYPE-MISSING-FIELD"});
    expect_errors(
        program + "fn f() { let a = Shape.Rect { w: 1.0, h: true }; }",
        {"E-TYPE-MISMATCH"}
    );
}

TEST(Enums, UnitVariantIsNotCallable) {
    expect_errors("enum C { Red }\nfn f() { let c = C.Red(); }", {"E-TYPE-NOT-CALLABLE"});
}

TEST(Enums, VariantsAreTheEnumType) {
    expect_ok("enum C { Red, Green }\nfn pick() -> C { return C.Green; }");
    expect_errors(
        "enum C { Red }\nenum D { Blue }\nfn pick() -> C { return D.Blue; }",
        {"E-TYPE-MISMATCH"}
    );
}

TEST(Enums, OptionAndResultConstructors) {
    const Checked checked(
        "fn f() { let a: Option<i32> = Some(1); let b: Result<u8, bool> = Ok(1); "
        "let c: Result<u8, bool> = Err(true); }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("b"), "Result<u8, bool>");
}

TEST(Enums, ResultErrorPayloadIsChecked) {
    expect_errors("fn f() { let c: Result<u8, bool> = Err(5); }", {"E-TYPE-MISMATCH"});
}

TEST(Enums, MethodsOnEnums) {
    expect_ok(
        "enum Shape { Circle(f32), Square(f32) }\n"
        "extend Shape { fn name(&self) -> string_view { return \"shape\"; } }\n"
        "fn f(s: Shape) { let n = s.name(); }"
    );
}

TEST(Enums, FieldAccessOnEnumIsAnError) {
    expect_errors("enum E { A }\nfn f(e: E) { let x = e.a; }", {"E-TYPE-UNKNOWN-FIELD"});
}

TEST(Generics, StructTypeArguments) {
    const Checked checked(
        "struct Box<T> { value: T; }\nfn f() { let b = Box { value: 5u8 }; let v = b.value; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("b"), "Box<u8>");
    EXPECT_EQ(checked.binding_type("v"), "u8");
}

TEST(Generics, StructAnnotations) {
    expect_ok("struct Box<T> { value: T; }\nfn f(b: Box<i32>) { let v: i32 = b.value; }");
    expect_errors(
        "struct Box<T> { value: T; }\nfn f(b: Box<i32>) { let v: bool = b.value; }",
        {"E-TYPE-MISMATCH"}
    );
    expect_errors("struct Box<T> { value: T; }\nfn f(b: Box) {}", {"E-TYPE-GENERIC-ARITY"});
}

TEST(Generics, StructLiteralChecksArguments) {
    expect_errors(
        "struct Pair<A, B> { a: A; b: B; }\nfn f() { let p: Pair<u8, bool> = Pair { a: 1, b: 2 }; "
        "}",
        {"E-TYPE-MISMATCH"}
    );
}

TEST(Generics, GenericMethodsOnGenericStructs) {
    const Checked checked(
        "struct Box<T> { value: T; fn get(&self) -> T { return value; } "
        "fn set(&mut self, v: T) { value = v; } }\n"
        "fn f() { var b = Box { value: 1u8 }; b.set(2); let x = b.get(); }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "u8");
}

TEST(Generics, GenericMethodArgumentsAreChecked) {
    expect_errors(
        "struct Box<T> { value: T; fn set(&mut self, v: T) { value = v; } }\n"
        "fn f() { var b = Box { value: 1u8 }; b.set(true); }",
        {"E-TYPE-MISMATCH"}
    );
}

TEST(Generics, GenericEnums) {
    expect_ok(
        "enum Either<L, R> { Left(L), Right(R) }\n"
        "fn f() { let a: Either<u8, bool> = Either.Left(1); let b: Either<u8, bool> = "
        "Either.Right(true); }"
    );
    expect_errors(
        "enum Either<L, R> { Left(L), Right(R) }\n"
        "fn f() { let a: Either<u8, bool> = Either.Left(true); }",
        {"E-TYPE-MISMATCH"}
    );
}

TEST(Derives, CopySatisfiesCopyBounds) {
    expect_ok(
        "@derive(Copy) struct P { x: i32; }\n"
        "fn copy<T: Copy>(value: T) -> T { return value; }\n"
        "fn f(p: P) -> P { return copy(p); }"
    );
}

TEST(Derives, EqAllowsStructuralEquality) {
    expect_ok(
        "@derive(Eq) struct P { x: i32; }\n"
        "fn f(a: P, b: P) -> bool { return a == b; }\n"
        "fn same<T: Eq>(a: T, b: T) -> bool { return a == b; }\n"
        "fn g(a: P, b: P) -> bool { return same(a, b); }"
    );
}

TEST(Derives, DerivesWorkOnEnums) {
    expect_ok(
        "@derive(Copy, Eq) enum Color { Red, Green }\n"
        "fn same<T: Eq>(a: T, b: T) -> bool { return a == b; }\n"
        "fn f(a: Color, b: Color) -> bool { return same(a, b); }"
    );
}

TEST(Derives, UnknownDeriveIsRejected) {
    expect_errors("@derive(Ordered) struct P { x: i32; }", {"E-TYPE-DERIVE"});
}

TEST(Derives, EqIsRejectedOnUnions) {
    expect_errors("@repr(union) @derive(Eq) struct U { x: i32; y: f64; }", {"E-TYPE-DERIVE"});
    expect_errors("@repr(union) struct U: Eq { x: i32; y: f64; }", {"E-TYPE-DERIVE"});
}

TEST(Unions, InitializerSetsOneField) {
    expect_ok(
        "@repr(union) struct U { x: i32; y: f64; }\n"
        "fn f() -> f64 { let u = U { y: 1.0 }; return u.y; }"
    );
    expect_errors(
        "@repr(union) struct U { x: i32; y: i32; }\nfn f() { let u = U { x: 1, y: 2 }; }",
        {"E-TYPE-MISMATCH"}
    );
    expect_errors(
        "@repr(union) struct U { x: i32; y: i32; }\nfn f() { let u = U {}; }",
        {"E-TYPE-MISMATCH"}
    );
}
TEST(ModuleAttributes, ReloadableIsAccepted) {
    expect_ok("@reloadable\nmodule shapes;\n\npub struct Point {\n    x: i32;\n}\n");
}

TEST(ModuleAttributes, UnknownAttributeIsRejected) {
    expect_errors("@hot\nmodule shapes;\n", {"E-MODULE-ATTR"});
}

TEST(ModuleAttributes, ReloadableTakesNoArguments) {
    expect_errors("@reloadable(1)\nmodule shapes;\n", {"E-MODULE-ATTR"});
}

TEST(State, RequiresReprC) {
    expect_errors("@state struct Counter { value: i64; }", {"E-STATE"});
}

TEST(State, AcceptedOnReprCStruct) {
    expect_ok("@repr(C)\n@state\nstruct Counter { value: i64; }");
}

TEST(State, RejectedOnEnums) {
    expect_errors("@state enum Mode { Off }", {"E-STATE"});
}

TEST(State, RejectedOnUnions) {
    expect_errors("@repr(union)\n@state\nstruct U { x: i32; y: f32; }", {"E-STATE"});
}

TEST(State, DuplicateIsRejected) {
    expect_errors("@repr(C)\n@state\n@state\nstruct Counter { value: i64; }", {"E-STATE"});
}

TEST(State, TakesNoArguments) {
    expect_errors("@repr(C)\n@state(1)\nstruct Counter { value: i64; }", {"E-STATE"});
}

TEST(State, OnlyOneStructPerPackage) {
    expect_errors(
        "@repr(C)\n@state\nstruct A { x: i32; }\n"
        "@repr(C)\n@state\nstruct B { y: i32; }",
        {"E-STATE"}
    );
}

TEST(Attributes, MustUseWarnsWhenIgnored) {
    const Checked checked(
        "@must_use\n"
        "fn compute() -> i32 { return 1; }\n"
        "fn f() { compute(); }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-MUST-USE"}));
}

TEST(Attributes, MustUseIsSilentWhenBound) {
    const Checked checked(
        "@must_use\n"
        "fn compute() -> i32 { return 1; }\n"
        "fn f() -> i32 { let value = compute(); return value; }\n"
    );
    EXPECT_TRUE(checked.warnings().empty());
}

TEST(Attributes, DeprecatedWarnsOnCall) {
    const Checked checked(
        "@deprecated(\"use compute instead\")\n"
        "fn old() -> i32 { return 1; }\n"
        "fn f() -> i32 { return old(); }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED"}));
}

TEST(Attributes, MustUseWarnsOnMethod) {
    const Checked checked(
        "struct Box {\n"
        "    value: i32;\n"
        "    @must_use fn get(&self) -> i32 { return self.value; }\n"
        "}\n"
        "fn f(b: Box) { b.get(); }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-MUST-USE"}));
}

TEST(Attributes, UnknownItemAttributeIsRejected) {
    expect_errors("@must_ues fn f() {}", {"E-TYPE-ATTR"});
}

TEST(Attributes, FunctionAttributesAreAccepted) {
    expect_ok("@inline @must_use @checkfree fn f() -> i32 { return 1; }");
    expect_ok("@noinline @deprecated(\"old\") fn f() {}");
}

TEST(Attributes, DeprecatedTypeAndConstantWarn) {
    const Checked checked(
        "@deprecated(\"use New\")\n"
        "struct Old { x: i32; }\n"
        "@deprecated(\"use LIMIT\")\n"
        "const N: i32 = 1;\n"
        "fn f() -> i32 { let value: Old = Old { x: 1 }; return value.x + N; }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED", "W-TYPE-DEPRECATED"}));
}

TEST(Attributes, DeprecatedFieldReadWarns) {
    const Checked checked(
        "struct Reading { @deprecated(\"use second\") first: i32; second: i32; }\n"
        "fn f(r: Reading) -> i32 { return r.first; }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED"}));
}

TEST(Attributes, DeprecatedFieldInitializerWarns) {
    const Checked checked(
        "struct Reading { @deprecated(\"use second\") first: i32; second: i32; }\n"
        "fn f() -> Reading { return Reading { first: 1, second: 2 }; }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED"}));
}

TEST(Attributes, DeprecatedFieldSelfAccessWarns) {
    const Checked checked(
        "struct Reading {\n"
        "    @deprecated(\"use second\") first: i32;\n"
        "    second: i32;\n"
        "    fn read(&self) -> i32 { return self.first; }\n"
        "}\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED"}));
}

TEST(Attributes, DeprecatedTupleVariantConstructionWarns) {
    const Checked checked(
        "enum Mode { @deprecated(\"use New\") Old(i32), New }\n"
        "fn f() -> Mode { return Mode.Old(1); }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED"}));
}

TEST(Attributes, DeprecatedUnitVariantValueWarns) {
    const Checked checked(
        "enum Mode { @deprecated(\"use New\") Old, New }\n"
        "fn f() -> Mode { return Mode.Old; }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED"}));
}

TEST(Attributes, DeprecatedStructVariantConstructionWarns) {
    const Checked checked(
        "enum Mode { @deprecated(\"use New\") Old { value: i32 }, New }\n"
        "fn f() -> Mode { return Mode.Old { value: 1 }; }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED"}));
}

TEST(Attributes, DeprecatedStructVariantPatternWarns) {
    const Checked checked(
        "enum Mode { @deprecated(\"use New\") Old { value: i32 }, New }\n"
        "fn f(m: Mode) -> i32 { return match m { Mode.Old { value } => value, Mode.New => 0 }; }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED"}));
}

TEST(Attributes, DeprecatedVariantPatternWarns) {
    const Checked checked(
        "enum Mode { @deprecated(\"use New\") Old, New }\n"
        "fn f(m: Mode) -> i32 { return match m { Mode.Old => 1, Mode.New => 2 }; }\n"
    );
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-DEPRECATED"}));
}

TEST(Attributes, NonDeprecatedMembersStaySilent) {
    const Checked checked(
        "struct Reading { x: i32; @deprecated(\"old\") y: i32; }\n"
        "enum Mode { Old, New }\n"
        "fn f(r: Reading, m: Mode) -> i32 { return match m { Mode.Old => r.x, Mode.New => 0 }; }\n"
    );
    EXPECT_TRUE(checked.warnings().empty());
}

TEST(Attributes, DeprecatedMemberDeclarationIsSilent) {
    const Checked checked(
        "struct Reading { @deprecated(\"old\") x: i32; }\n"
        "enum Mode { @deprecated(\"old\") Old, New }\n"
        "fn f() {}\n"
    );
    EXPECT_TRUE(checked.warnings().empty());
}

TEST(Attributes, DeprecatedFieldNeedsOneString) {
    expect_errors("struct Reading { @deprecated x: i32; }", {"E-TYPE-ATTR"});
    expect_errors("struct Reading { @deprecated(1) x: i32; }", {"E-TYPE-ATTR"});
    expect_errors("struct Reading { @deprecated(\"a\", \"b\") x: i32; }", {"E-TYPE-ATTR"});
}

TEST(Attributes, DeprecatedVariantNeedsOneString) {
    expect_errors("enum Mode { @deprecated Old, New }", {"E-TYPE-ATTR"});
    expect_errors("enum Mode { @deprecated(1) Old, New }", {"E-TYPE-ATTR"});
    expect_errors("enum Mode { @deprecated(\"a\", \"b\") Old, New }", {"E-TYPE-ATTR"});
}

TEST(Attributes, UnknownMemberAttributeIsRejected) {
    expect_errors("struct Reading { @must_use x: i32; }", {"E-TYPE-ATTR"});
    expect_errors("enum Mode { @must_use Old, New }", {"E-TYPE-ATTR"});
}

}
