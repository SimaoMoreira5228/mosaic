#include <gtest/gtest.h>

#include "check_fixture.hpp"

namespace mosaic::sema {

TEST(Operators, ArithmeticKeepsOperandType) {
    const Checked checked(
        "fn f(a: u8, b: u8, x: f32, y: f32) { let s = a + b; let p = x * y; let r = a % b; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("s"), "u8");
    EXPECT_EQ(checked.binding_type("p"), "f32");
    EXPECT_EQ(checked.binding_type("r"), "u8");
}

TEST(Operators, NoImplicitWidening) {
    expect_errors("fn f(a: u8, b: u16) { let s = a + b; }", {"E-TYPE-BINARY-OP"});
    expect_errors("fn f(a: i32, b: i64) { let s = a * b; }", {"E-TYPE-BINARY-OP"});
}

TEST(Operators, NoImplicitIntegerToFloat) {
    expect_errors("fn f(a: i32, b: f32) { let s = a + b; }", {"E-TYPE-BINARY-OP"});
}

TEST(Operators, LiteralAdaptsToOtherOperand) {
    const Checked checked("fn f(a: u8, x: f32) { let s = a + 1; let p = x * 2.0; let q = 3 - a; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("s"), "u8");
    EXPECT_EQ(checked.binding_type("q"), "u8");
}

TEST(Operators, LiteralOperandRangeIsChecked) {
    expect_errors("fn f(a: u8) { let s = a + 256; }", {"E-TYPE-LITERAL-RANGE"});
}

TEST(Operators, IntegerLiteralIsNotAFloatOperand) {
    expect_errors("fn f(x: f32) { let s = x * 2; }", {"E-TYPE-BINARY-OP"});
}

TEST(Operators, ArithmeticRequiresNumbers) {
    expect_errors("fn f(a: bool, b: bool) { let s = a + b; }", {"E-TYPE-BINARY-OP"});
    expect_errors("fn f(a: string_view, b: string_view) { let s = a + b; }", {"E-TYPE-BINARY-OP"});
    expect_errors("fn f(a: char, b: char) { let s = a - b; }", {"E-TYPE-BINARY-OP"});
}

TEST(Operators, ComparisonsYieldBool) {
    const Checked checked(
        "fn f(a: i32, b: i32, c: char, s: string_view) {"
        " let x = a < b; let y = a == b; let z = c >= 'a'; let w = s != \"q\"; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "bool");
    EXPECT_EQ(checked.binding_type("y"), "bool");
    EXPECT_EQ(checked.binding_type("z"), "bool");
    EXPECT_EQ(checked.binding_type("w"), "bool");
}

TEST(Operators, ComparisonOperandsMustMatch) {
    expect_errors("fn f(a: i32, b: u32) { let x = a < b; }", {"E-TYPE-BINARY-OP"});
    expect_errors("fn f(a: i32) { let x = a == true; }", {"E-TYPE-BINARY-OP"});
}

TEST(Operators, BoolsAreNotOrdered) {
    expect_errors("fn f(a: bool, b: bool) { let x = a < b; }", {"E-TYPE-BINARY-OP"});
    expect_ok("fn f(a: bool, b: bool) { let x = a == b; }");
}

TEST(Operators, LogicalOperatorsNeedBools) {
    expect_ok("fn f(a: bool, b: bool) { let x = a && b || !a; }");
    expect_errors("fn f(a: i32, b: bool) { let x = a && b; }", {"E-TYPE-MISMATCH"});
}

TEST(Operators, NotRequiresBool) {
    expect_errors("fn f(a: i32) { let x = !a; }", {"E-TYPE-UNARY-OP"});
}

TEST(Operators, NegationRules) {
    expect_ok("fn f(a: i32, b: f64) { let x = -a; let y = -b; }");
    expect_errors("fn f(a: u32) { let x = -a; }", {"E-TYPE-UNARY-OP"});
    expect_errors("fn f(a: bool) { let x = -a; }", {"E-TYPE-UNARY-OP"});
}

TEST(Operators, BitwiseOperators) {
    expect_ok(
        "fn f(a: u32, b: u32, c: bool) { let x = a & b | a ^ b; let y = ~a; let z = c & c; }"
    );
    expect_errors("fn f(a: f32, b: f32) { let x = a & b; }", {"E-TYPE-BINARY-OP"});
    expect_errors("fn f(a: f32) { let x = ~a; }", {"E-TYPE-UNARY-OP"});
}

TEST(Operators, ShiftsAllowDifferentRightOperand) {
    const Checked checked("fn f(a: u64, n: u8) { let x = a << n; let y = a >> 3; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "u64");
    expect_errors("fn f(a: f32, n: u8) { let x = a << n; }", {"E-TYPE-BINARY-OP"});
}

TEST(Operators, UserTypesDispatchThroughMethods) {
    const std::string program =
        "struct P : Add, Sub, Ordered {\n"
        "    x: i32;\n"
        "    pub fn add(self, other: P) -> P { return P { x: self.x + other.x }; }\n"
        "    pub fn sub(self, other: P) -> P { return P { x: self.x - other.x }; }\n"
        "    pub fn lt(&self, other: &P) -> bool { return self.x < other.x; }\n"
        "    pub fn le(&self, other: &P) -> bool { return self.x <= other.x; }\n"
        "}\n";

    expect_ok(
        program +
        "fn f(a: P, b: P) { let c = a + b; let d = a - b; let e = a < b; let g = a <= b; }"
    );
}

TEST(Operators, UserTypesNeedTheInterfaceAndMethod) {
    const std::string program =
        "struct P {\n"
        "    x: i32;\n"
        "    pub fn add(self, other: P) -> P { return P { x: self.x + other.x }; }\n"
        "}\n";

    expect_errors(program + "fn f(a: P, b: P) { let c = a + b; }", {"E-TYPE-BINARY-OP"});
    expect_errors(
        "struct Q : Add { x: i32; }\nfn f(a: Q, b: Q) { let c = a + b; }",
        {"E-TYPE-INTERFACE-MISSING", "E-TYPE-UNKNOWN-METHOD", "E-TYPE-BINARY-OP"}
    );
}

TEST(Operators, UserOperatorMethodsMustMatchTheInterface) {
    expect_errors(
        "struct P : Add {\n"
        "    x: i32;\n"
        "    pub fn add(&self, other: &P) -> P { return P { x: self.x + other.x }; }\n"
        "}\n",
        {"E-TYPE-INTERFACE-MISMATCH"}
    );
}

TEST(Operators, CompoundAssignment) {
    expect_ok("fn f() { var a: u8 = 1; a += 2; a -= 1; a *= 3; a /= 1; a %= 5; a <<= 1; a |= 1; }");
    expect_errors("fn f() { var a: u8 = 1; var b: u16 = 2; a += b; }", {"E-TYPE-BINARY-OP"});
    expect_errors("fn f() { var a = true; a += 1; }", {"E-TYPE-BINARY-OP"});
}

TEST(Operators, AssignmentChecksTypes) {
    expect_ok("fn f() { var a: u8 = 1; a = 2; }");
    expect_errors("fn f() { var a: u8 = 1; a = true; }", {"E-TYPE-MISMATCH"});
    expect_errors("fn f() { var a: u8 = 1; a = 300; }", {"E-TYPE-LITERAL-RANGE"});
}

TEST(Operators, CastsBetweenNumbers) {
    const Checked checked(
        "fn f(a: i32, b: f64, c: u8) {"
        " let x = a as f32; let y = b as i64; let z = c as u64; let w = 300 as u8; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "f32");
    EXPECT_EQ(checked.binding_type("y"), "i64");
    EXPECT_EQ(checked.binding_type("w"), "u8");
}

TEST(Operators, CastsWithBoolAndChar) {
    expect_ok(
        "fn f(b: bool, c: char, n: u8) { let x = b as i32; let y = c as u32; let z = n as char; }"
    );
    expect_errors("fn f(n: i32) { let z = n as char; }", {"E-TYPE-CAST"});
    expect_errors("fn f(n: i32) { let z = n as bool; }", {"E-TYPE-CAST"});
}

TEST(Operators, InvalidCasts) {
    expect_errors("fn f(s: string_view) { let x = s as i32; }", {"E-TYPE-CAST"});
    expect_errors("fn f(a: f32) { let x = a as string_view; }", {"E-TYPE-CAST"});
}

TEST(Operators, CastsOfCAliases) {
    expect_ok("fn f(a: c_int, b: i32) { let x = a as i32; let y = b as c_int; }");
}

TEST(Operators, EnumToIntegerCast) {
    expect_ok("enum Color { Red, Green }\nfn f(c: Color) { let x = c as u8; }");
    expect_errors(
        "enum Shape { Circle(f32) }\nfn f(s: Shape) { let x = s as u8; }",
        {"E-TYPE-CAST"}
    );
}

TEST(Operators, ReferencesAndDereference) {
    const Checked checked("fn f(r: &i32, m: &mut u8) { let a = *r; let b = *m; let c = &a; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("a"), "i32");
    EXPECT_EQ(checked.binding_type("b"), "u8");
    EXPECT_EQ(checked.binding_type("c"), "&i32");
}

TEST(Operators, CannotDereferenceValues) {
    expect_errors("fn f(a: i32) { let x = *a; }", {"E-TYPE-UNARY-OP"});
}

TEST(Operators, ReferencesDoNotAutoDerefInArithmetic) {
    expect_errors("fn f(r: &i32) { let x = r + 1; }", {"E-TYPE-BINARY-OP"});
    expect_ok("fn f(r: &i32) { let x = *r + 1; }");
}

TEST(Mutability, AssigningToLetBinding) {
    expect_errors("fn f() { let a = 1; a = 2; }", {"E-TYPE-MUTABILITY"});
    expect_errors("fn f() { let a = 1; a += 2; }", {"E-TYPE-MUTABILITY"});
}

TEST(Mutability, AssigningToParameter) {
    expect_errors("fn f(a: i32) { a = 2; }", {"E-TYPE-MUTABILITY"});
}

TEST(Mutability, VarBindingsAreMutable) {
    expect_ok("fn f() { var a = 1; a = 2; a += 1; }");
}

TEST(Mutability, AssigningThroughSharedReference) {
    expect_errors("fn f(r: &i32) { *r = 2; }", {"E-TYPE-MUTABILITY"});
}

TEST(Mutability, AssigningThroughMutableReference) {
    expect_ok("fn f(r: &mut i32) { *r = 2; *r += 1; }");
}

TEST(Mutability, FieldOfImmutableBinding) {
    const std::string program = "struct P { x: i32; y: i32; }\n";

    expect_errors(program + "fn f() { let p = P { x: 1, y: 2 }; p.x = 3; }", {"E-TYPE-MUTABILITY"});
    expect_ok(program + "fn f() { var p = P { x: 1, y: 2 }; p.x = 3; }");
}

TEST(Mutability, FieldThroughReferences) {
    const std::string program = "struct P { x: i32; y: i32; }\n";

    expect_errors(program + "fn f(p: &P) { p.x = 3; }", {"E-TYPE-MUTABILITY"});
    expect_ok(program + "fn f(p: &mut P) { p.x = 3; }");
}

TEST(Mutability, NestedFields) {
    const std::string program = "struct In { v: i32; }\nstruct Out { a: In; }\n";

    expect_errors(program + "fn f(o: &Out) { o.a.v = 1; }", {"E-TYPE-MUTABILITY"});
    expect_ok(program + "fn f(o: &mut Out) { o.a.v = 1; }");
    expect_errors(
        program + "fn f() { let o = Out { a: In { v: 0 } }; o.a.v = 1; }",
        {"E-TYPE-MUTABILITY"}
    );
}

TEST(Mutability, ImplicitFieldInSharedMethod) {
    expect_errors("struct C { n: u32; fn bump(&self) { n += 1; } }", {"E-TYPE-MUTABILITY"});
    expect_ok("struct C { n: u32; fn bump(&mut self) { n += 1; } }");
}

TEST(Mutability, SelfFieldAssignment) {
    expect_errors("struct C { n: u32; fn set(&self) { self.n = 1; } }", {"E-TYPE-MUTABILITY"});
    expect_ok("struct C { n: u32; fn set(&mut self) { self.n = 1; } }");
}

TEST(Mutability, ConsumingSelfIsImmutable) {
    expect_errors("struct C { n: u32; fn eat(self) { n = 1; } }", {"E-TYPE-MUTABILITY"});
}

TEST(Mutability, MutableBorrowNeedsMutablePlace) {
    expect_errors("fn f() { let a = 1; let r = &mut a; }", {"E-TYPE-MUTABILITY"});
    expect_ok("fn f() { var a = 1; let r = &mut a; *r = 2; }");
    expect_errors("fn f(r: &i32) { let q = &mut *r; }", {"E-TYPE-MUTABILITY"});
}

TEST(Mutability, MutableMethodNeedsMutableReceiver) {
    const std::string program = "struct C { n: u32; fn bump(&mut self) { n += 1; } }\n";

    expect_errors(program + "fn f() { let c = C { n: 0 }; c.bump(); }", {"E-TYPE-MUTABILITY"});
    expect_ok(program + "fn f() { var c = C { n: 0 }; c.bump(); }");
    expect_errors(program + "fn f(c: &C) { c.bump(); }", {"E-TYPE-MUTABILITY"});
    expect_ok(program + "fn f(c: &mut C) { c.bump(); }");
}

TEST(Mutability, InvalidAssignmentTargets) {
    expect_errors("fn g() -> i32 { return 1; }\nfn f() { g() = 2; }", {"E-TYPE-ASSIGN-TARGET"});
    expect_errors("const K: i32 = 1;\nfn f() { K = 2; }", {"E-TYPE-ASSIGN-TARGET"});
    expect_errors("fn f() { 1 = 2; }", {"E-TYPE-ASSIGN-TARGET"});
}

TEST(Unsafe, RawDereferenceNeedsUnsafe) {
    expect_errors("fn f(p: raw<u8>) { let x = *p; }", {"E-TYPE-UNSAFE"});
}

TEST(Unsafe, StrictModuleStillNeedsUnsafe) {
    expect_errors("module strict;\nfn f(p: raw<u8>) -> u8 { return *p; }", {"E-TYPE-UNSAFE"});
}

TEST(Unsafe, PermissiveModuleAllowsRawOperations) {
    const Checked checked(
        "module legacy;\n"
        "@permissive;\n"
        "unsafe fn danger() {}\n"
        "fn read(p: raw<u8>) -> u8 { return *p; }\n"
        "fn address(value: usize) -> raw<u8> { return value as raw<u8>; }\n"
        "fn call() { danger(); }\n"
    );

    expect_ok(checked);
}

TEST(Unsafe, PermissiveModuleKeepsBorrowChecks) {
    expect_errors(
        "module legacy;\n"
        "@permissive;\n"
        "struct Counter { fn bump(&mut self) {} }\n"
        "fn f(counter: &Counter) { counter.bump(); }\n",
        {"E-TYPE-MUTABILITY"}
    );
}

TEST(Unsafe, ModuleAttributeValidation) {
    expect_errors("module legacy;\n@permissive;\n@permissive;\n", {"E-TYPE-ATTR"});
    expect_errors("module legacy;\n@permissive(1);\n", {"E-TYPE-ATTR"});
    expect_errors("module legacy;\n@permissive();\n", {"E-TYPE-ATTR"});
    expect_errors("module legacy;\n@reloadable;\n", {"E-TYPE-ATTR"});
    expect_errors("module legacy;\n@bogus;\n", {"E-TYPE-ATTR"});
}

TEST(Unsafe, UnsafeBlockAllowsRawDereference) {
    const Checked checked("fn f(p: raw<u8>) { unsafe { let x = *p; } }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "u8");
}

TEST(Unsafe, UnsafeFunctionAllowsRawDereference) {
    expect_ok("unsafe fn f(p: raw<u8>) -> u8 { return *p; }");
}

TEST(Unsafe, CallingUnsafeFunction) {
    const std::string program = "unsafe fn danger() {}\n";

    expect_errors(program + "fn f() { danger(); }", {"E-TYPE-UNSAFE"});
    expect_ok(program + "fn f() { unsafe { danger(); } }");
    expect_ok(program + "unsafe fn g() { danger(); }");
}

TEST(Unsafe, UnsafeDoesNotLeakOutOfTheBlock) {
    expect_errors("fn f(p: raw<u8>) { unsafe { let a = *p; } let b = *p; }", {"E-TYPE-UNSAFE"});
}

TEST(Unsafe, UnsafeMethodCalls) {
    const std::string program = "struct S { unsafe fn danger(&self) {} }\n";

    expect_errors(program + "fn f(s: &S) { s.danger(); }", {"E-TYPE-UNSAFE"});
    expect_ok(program + "fn f(s: &S) { unsafe { s.danger(); } }");
}

TEST(Unsafe, IntegerToPointerCastNeedsUnsafe) {
    expect_errors("fn f(a: usize) { let p = a as raw<u8>; }", {"E-TYPE-UNSAFE"});
    expect_ok("fn f(a: usize) { unsafe { let p = a as raw<u8>; } }");
    expect_ok("fn f(p: raw<u8>) { let a = p as usize; }");
}

TEST(Unsafe, NullIsARawPointer) {
    expect_ok("fn f() { let p: raw<u8> = null; }");
    expect_errors("fn f() { let p: u8 = null; }", {"E-TYPE-MISMATCH"});
}

TEST(Intrinsics, WrappingArithmeticTakesTheOperandType) {
    const Checked checked(
        "fn f(a: u8, b: u8) { let x = wrapping_add(a, b); let y = wrapping_sub(a, 1); let z = "
        "wrapping_mul(2i64, 3); }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "u8");
    EXPECT_EQ(checked.binding_type("y"), "u8");
    EXPECT_EQ(checked.binding_type("z"), "i64");
}

TEST(Intrinsics, WrappingArithmeticRejectsMixedOperands) {
    expect_errors("fn f(a: u8, b: u16) { let x = wrapping_add(a, b); }", {"E-TYPE-MISMATCH"});
}

TEST(Intrinsics, WrappingArithmeticNeedsIntegers) {
    expect_errors("fn f(a: f32, b: f32) { let x = wrapping_mul(a, b); }", {"E-TYPE-BINARY-OP"});
    expect_errors("fn f(a: bool) { let x = wrapping_add(a, a); }", {"E-TYPE-BINARY-OP"});
}

}
