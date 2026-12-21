#include <gtest/gtest.h>

#include "check_fixture.hpp"

namespace mosaic::sema {

namespace {

std::string clamp_fn() {
    return "fn clamp<T: Ordered>(value: T, low: T, high: T) -> T {\n"
           "    if value < low { return low; }\n"
           "    if value > high { return high; }\n"
           "    return value;\n"
           "}\n";
}

std::string drawable() {
    return "struct Canvas { n: u32; }\n"
           "interface Drawable { fn draw(&self, canvas: &mut Canvas); }\n";
}

}

TEST(GenericFunctions, ClampInfersFromArguments) {
    const Checked checked(
        clamp_fn() + "fn f() { let a = clamp(5, 0, 10); let b = clamp(1.5, 0.0, 2.0); }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a"), "i32");
    EXPECT_EQ(checked.binding_type("b"), "f64");
}

TEST(GenericFunctions, ExplicitTypeArguments) {
    const Checked checked(clamp_fn() + "fn f() { let a = clamp<u8>(5, 0, 10); }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a"), "u8");
}

TEST(GenericFunctions, ExplicitArgumentCountIsChecked) {
    expect_errors(
        clamp_fn() + "fn f() { let a = clamp<u8, u8>(5, 0, 10); }",
        {"E-TYPE-GENERIC-ARITY"}
    );
}

TEST(GenericFunctions, ArgumentsMustAgreeOnT) {
    expect_errors(
        clamp_fn() + "fn f(a: u8, b: u16) { let x = clamp(a, b, a); }",
        {"E-TYPE-MISMATCH"}
    );
}

TEST(GenericFunctions, LiteralRangeFollowsInferredT) {
    expect_errors(
        clamp_fn() + "fn f(a: u8) { let x = clamp(a, 0, 300); }",
        {"E-TYPE-LITERAL-RANGE"}
    );
}

TEST(GenericFunctions, BodyUsesBoundOperators) {
    expect_ok(clamp_fn());
}

TEST(GenericFunctions, BodyRejectsOperatorsWithoutBound) {
    expect_errors("fn lt<T>(a: T, b: T) -> bool { return a < b; }", {"E-TYPE-BINARY-OP"});
    expect_errors("fn eq<T>(a: T, b: T) -> bool { return a == b; }", {"E-TYPE-BINARY-OP"});
    expect_errors("fn add<T: Ordered>(a: T, b: T) -> T { return a + b; }", {"E-TYPE-BINARY-OP"});
}

TEST(GenericFunctions, EqBoundAllowsEquality) {
    expect_ok("fn eq<T: Eq>(a: T, b: T) -> bool { return a == b; }");
    expect_errors("fn lt<T: Eq>(a: T, b: T) -> bool { return a < b; }", {"E-TYPE-BINARY-OP"});
}

TEST(GenericFunctions, OrderedImpliesEq) {
    expect_ok("fn eq<T: Ordered>(a: T, b: T) -> bool { return a == b; }");
}

TEST(GenericFunctions, ArithmeticBounds) {
    expect_ok("fn add<T: Add>(a: T, b: T) -> T { return a + b; }");
}

TEST(GenericFunctions, ParametersAreOpaqueInsideTheBody) {
    expect_errors("fn f<T>(a: T) -> i32 { return a; }", {"E-TYPE-MISMATCH"});
    expect_errors("fn f<T>(a: T) -> T { return 1; }", {"E-TYPE-MISMATCH"});
    expect_ok("fn f<T>(a: T) -> T { return a; }");
}

TEST(GenericFunctions, BoundIsCheckedAtCallSites) {
    expect_errors(
        clamp_fn() + "struct P { x: i32; }\nfn f(a: P) { let x = clamp(a, a, a); }",
        {"E-TYPE-BOUND"}
    );
    expect_errors(clamp_fn() + "fn f(a: bool) { let x = clamp(a, a, a); }", {"E-TYPE-BOUND"});
}

TEST(GenericFunctions, ConformingStructsSatisfyBounds) {
    expect_ok(
        clamp_fn() +
        "struct P : Ordered {\n"
        "    x: i32;\n"
        "    pub fn lt(&self, other: &P) -> bool { return self.x < other.x; }\n"
        "    pub fn le(&self, other: &P) -> bool { return self.x <= other.x; }\n"
        "}\n"
        "fn f(a: P) { let x = clamp(a, a, a); }"
    );
}

TEST(GenericFunctions, ExtensionConformanceSatisfiesBounds) {
    expect_ok(
        clamp_fn() +
        "struct P { x: i32; }\n"
        "extend P : Ordered {\n"
        "    pub fn lt(&self, other: &P) -> bool { return self.x < other.x; }\n"
        "    pub fn le(&self, other: &P) -> bool { return self.x <= other.x; }\n"
        "}\n"
        "fn f(a: P) { let x = clamp(a, a, a); }"
    );
}

TEST(GenericFunctions, PrimitivesSatisfyBuiltinBounds) {
    expect_ok(
        clamp_fn() +
        "fn f(a: u8, b: f32, c: char, d: string_view) { let w = clamp(a, a, a); "
        "let x = clamp(b, b, b); let y = clamp(c, c, c); let z = clamp(d, d, d); }"
    );
}

TEST(GenericFunctions, ReferencesToOrderedAreOrdered) {
    expect_ok(clamp_fn() + "fn f(a: &i32) { let x = clamp(a, a, a); }");
}

TEST(GenericFunctions, ReturnTypeUsesTheParameter) {
    const Checked checked(
        "fn first<T>(a: T, b: T) -> T { return a; }\nfn f() { let x = first(1u8, 2); }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "u8");
}

TEST(GenericFunctions, SliceElementInference) {
    const Checked checked(
        "fn head<T>(data: slice<T>) -> Option<&T> {\n"
        "    if data.length == 0 { return None; }\n"
        "    return Some(&data[0]);\n"
        "}\n"
        "fn f(s: slice<u8>) { let h = head(s); }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("h"), "Option<&u8>");
}

TEST(GenericFunctions, MultipleParameters) {
    const Checked checked(
        "fn pair<A, B>(a: A, b: B) -> A { return a; }\nfn f() { let x = pair(true, 1u8); }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "bool");
}

TEST(GenericFunctions, GenericsInsideReferences) {
    expect_ok(
        "fn set<T>(slot: &mut T, v: T) { *slot = v; }\nfn f() { var a = 1u8; set(&mut a, 2); }"
    );
    expect_errors(
        "fn set<T>(slot: &mut T, v: T) { *slot = v; }\nfn f() { var a = 1u8; set(&mut a, true); }",
        {"E-TYPE-MISMATCH"}
    );
}

TEST(Interfaces, DeclaredMethodsMustBeImplemented) {
    expect_errors(
        drawable() + "struct Circle : Drawable { radius: f32; }",
        {"E-TYPE-INTERFACE-MISSING"}
    );
}

TEST(Interfaces, ImplementedMethodsPass) {
    expect_ok(
        drawable() +
        "struct Circle : Drawable { radius: f32; fn draw(&self, canvas: &mut Canvas) { canvas.n += "
        "1; } }"
    );
}

TEST(Interfaces, ReceiverMustMatch) {
    expect_errors(
        drawable() +
            "struct Circle : Drawable { radius: f32; fn draw(&mut self, canvas: &mut Canvas) { } }",
        {"E-TYPE-INTERFACE-MISMATCH"}
    );
}

TEST(Interfaces, ParameterTypesMustMatch) {
    expect_errors(
        drawable() +
            "struct Circle : Drawable { radius: f32; fn draw(&self, canvas: &Canvas) { } }",
        {"E-TYPE-INTERFACE-MISMATCH"}
    );
    expect_errors(
        drawable() + "struct Circle : Drawable { radius: f32; fn draw(&self) { } }",
        {"E-TYPE-INTERFACE-MISMATCH"}
    );
}

TEST(Interfaces, ReturnTypeMustMatch) {
    expect_errors(
        "interface Sized { fn size(&self) -> u32; }\n"
        "struct A : Sized { fn size(&self) -> u64 { return 1; } }",
        {"E-TYPE-INTERFACE-MISMATCH"}
    );
    expect_ok(
        "interface Sized { fn size(&self) -> u32; }\n"
        "struct A : Sized { fn size(&self) -> u32 { return 1; } }"
    );
}

TEST(Interfaces, OutputTypeParametersAreBoundByTheConformance) {
    const std::string source = "interface Source<Item> { fn next(&mut self) -> Option<Item>; }\n";
    expect_ok(
        source +
        "struct Counter : Source<u64> { n: u64; fn next(&mut self) -> Option<u64> { return None; } "
        "}"
    );
    expect_errors(
        source +
            "struct Counter : Source<u64> { n: u64; fn next(&mut self) -> Option<bool> { return "
            "None; } }",
        {"E-TYPE-INTERFACE-MISMATCH"}
    );
}

TEST(Interfaces, GenericImplementorsBindTheOutputThroughTheirOwnParameters) {
    const std::string source = "interface Source<Item> { fn next(&mut self) -> Option<Item>; }\n";
    expect_ok(
        source +
        "struct Cell<T> : Source<T> { value: Option<T>; fn next(&mut self) -> Option<T> { return "
        "None; } }"
    );
    expect_errors(
        source +
            "struct Cell<T> : Source<T> { value: Option<T>; fn next(&mut self) -> Option<u8> { "
            "return None; } }",
        {"E-TYPE-INTERFACE-MISMATCH"}
    );
}

TEST(Interfaces, BoundedParametersSeeTheOutputTypeOfTheirBound) {
    const Checked checked(
        "interface Source<Item> { fn next(&mut self) -> Option<Item>; }\n"
        "fn first<S: Source<u64>>(s: S) -> Option<u64> { var it = s; let found = it.next(); return "
        "found; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("found"), "Option<u64>");
}

TEST(Interfaces, SelfInSignaturesMatchesTheImplementor) {
    expect_ok(
        "interface Cmp { fn same(&self, other: &Self) -> bool; }\n"
        "struct A : Cmp { n: i32; fn same(&self, other: &A) -> bool { return n == other.n; } }"
    );
    expect_errors(
        "interface Cmp { fn same(&self, other: &Self) -> bool; }\n"
        "struct A : Cmp { n: i32; fn same(&self, other: &i32) -> bool { return true; } }",
        {"E-TYPE-INTERFACE-MISMATCH"}
    );
}

TEST(Interfaces, StaticMethodsInInterfaces) {
    expect_ok(
        "interface Zero { static fn zero() -> Self; }\n"
        "struct A : Zero { n: i32; static fn zero() -> A { return A { n: 0 }; } }"
    );
    expect_errors(
        "interface Zero { static fn zero() -> Self; }\nstruct A : Zero { n: i32; }",
        {"E-TYPE-INTERFACE-MISSING"}
    );
}

TEST(Interfaces, ExtensionsCanImplementInterfaces) {
    expect_ok(
        drawable() +
        "struct Circle { radius: f32; }\n"
        "extend Circle : Drawable { fn draw(&self, canvas: &mut Canvas) { } }"
    );
    expect_errors(
        drawable() + "struct Circle { radius: f32; }\nextend Circle : Drawable { }",
        {"E-TYPE-INTERFACE-MISSING"}
    );
}

TEST(Interfaces, InheritedInterfaceMethodsAreRequired) {
    expect_errors(
        "interface Named { fn name(&self) -> u32; }\n"
        "interface Greeter : Named { fn greet(&self); }\n"
        "struct A : Greeter { fn greet(&self) { } }",
        {"E-TYPE-INTERFACE-MISSING"}
    );
}

TEST(Interfaces, InheritedGenericArgumentsAreChecked) {
    const std::string interfaces = "interface Base<T> { fn take(&self, value: T); }\n"
                                   "interface Derived<U> : Base<U> { }\n";
    expect_ok(interfaces + "struct Good : Derived<u32> { fn take(&self, value: u32) {} }");
    expect_errors(
        interfaces + "struct Bad : Derived<u32> { fn take(&self, value: bool) {} }",
        {"E-TYPE-INTERFACE-MISMATCH"}
    );
}

TEST(Interfaces, GenericMethodSignaturesAreChecked) {
    const std::string interface = "interface Mapper { fn map<T>(&self, value: T) -> T; }\n";
    expect_ok(
        interface + "struct Good : Mapper { fn map<U>(&self, value: U) -> U { return value; } }"
    );
    expect_errors(
        interface + "struct Bad : Mapper { fn map<U>(&self, value: U) -> bool { return true; } }",
        {"E-TYPE-INTERFACE-MISMATCH"}
    );
}

TEST(Interfaces, GenericMethodCannotStrengthenItsBounds) {
    const std::string interface = "interface Mapper { fn map<T>(&self, value: T); }\n";
    expect_errors(
        interface + "struct Bad : Mapper { fn map<U: Copy>(&self, value: U) {} }",
        {"E-TYPE-INTERFACE-MISMATCH"}
    );
    expect_ok(
        "interface Mapper { fn map<T: Copy>(&self, value: T); }\n"
        "struct Good : Mapper { fn map<U: Copy>(&self, value: U) {} }"
    );
}

TEST(Interfaces, BuiltinInterfacesAreNotChecked) {
    expect_ok("struct P : Eq { x: i32; }");
}

TEST(Interfaces, MultipleInterfaces) {
    expect_errors(
        "interface A { fn a(&self); }\ninterface B { fn b(&self); }\n"
        "struct S : A, B { fn a(&self) { } }",
        {"E-TYPE-INTERFACE-MISSING"}
    );
}

TEST(Interfaces, StaticMethodsThroughTypeParameterBounds) {
    const Checked checked(
        "interface Zero { static fn zero() -> Self; }\n"
        "struct A : Zero { n: i32; static fn zero() -> A { return A { n: 0 }; } }\n"
        "fn make<T: Zero>() -> T { return T.zero(); }"
    );

    expect_ok(checked);
}

TEST(Interfaces, InstanceMethodsCannotBeCalledOnTypeParameterName) {
    expect_errors(
        "interface Named { fn name(&self) -> u32; }\n"
        "fn ask<T: Named>() -> u32 { return T.name(); }",
        {"E-TYPE-STATIC-CALL"}
    );
}

TEST(Interfaces, MethodCallsThroughBounds) {
    const Checked checked(
        drawable() + "fn render<T: Drawable>(item: &T, c: &mut Canvas) { item.draw(c); }"
    );

    expect_ok(checked);
}

TEST(Interfaces, BoundMethodArgumentsAreChecked) {
    expect_errors(
        drawable() + "fn render<T: Drawable>(item: &T, c: &Canvas) { item.draw(c); }",
        {"E-TYPE-MISMATCH"}
    );
    expect_errors(
        drawable() + "fn render<T: Drawable>(item: &T) { item.draw(); }",
        {"E-TYPE-ARITY"}
    );
}

TEST(Interfaces, BoundMethodResultTypes) {
    const Checked checked(
        "interface Sized { fn size(&self) -> u32; }\n"
        "fn total<T: Sized>(item: &T) -> u32 { let s = item.size(); return s; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("s"), "u32");
}

TEST(Interfaces, UnknownMethodOnBoundedParameter) {
    expect_errors(
        drawable() + "fn render<T: Drawable>(item: &T) { item.paint(); }",
        {"E-TYPE-UNKNOWN-METHOD"}
    );
    expect_errors("fn f<T>(item: &T) { item.go(); }", {"E-TYPE-UNKNOWN-METHOD"});
}

TEST(Interfaces, SuperInterfaceMethodsThroughBounds) {
    expect_ok(
        "interface Named { fn name(&self) -> u32; }\n"
        "interface Greeter : Named { fn greet(&self); }\n"
        "fn f<T: Greeter>(item: &T) { let n = item.name(); item.greet(); }"
    );
}

TEST(Interfaces, BuiltinBoundsMakeMethodsOpaque) {
    expect_ok("fn f<T: Ordered>(item: &T) { item.cmp(item); }");
}

TEST(Interfaces, UserBoundCallSitesCheckConformance) {
    expect_errors(
        drawable() +
            "fn render<T: Drawable>(item: &T) { }\nstruct Plain { n: i32; }\n"
            "fn f(p: &Plain) { render(p); }",
        {"E-TYPE-BOUND"}
    );
    expect_ok(
        drawable() +
        "fn render<T: Drawable>(item: &T) { }\n"
        "struct Circle : Drawable { fn draw(&self, canvas: &mut Canvas) { } }\n"
        "fn f(p: &Circle) { render(p); }"
    );
}

TEST(Interfaces, BoundsOnGenericStructs) {
    expect_ok("struct Wrapper<T: Ordered> { value: T; }\nfn f() { let w = Wrapper { value: 3 }; }");
}

}
