#include <gtest/gtest.h>

#include <string>

#include "format_fixture.hpp"

namespace mosaic::fmt {

TEST(Format, EmptyFileStaysEmpty) {
    EXPECT_EQ(format_text(""), "");
    EXPECT_EQ(format_text("\n\n  \n"), "");
}

TEST(Format, NormalizesSpacingAroundDeclarations) {
    EXPECT_EQ(
        format_text("module  a.b ;import   c.d  as  e;const X:i32=1+2*3;"),
        "module a.b;\nimport c.d as e;\n\nconst X: i32 = 1 + 2 * 3;\n"
    );
}

TEST(Format, CImportsKeepSourceAndAlias) {
    EXPECT_EQ(
        format_text("import c \"include/net.h\" with \"include/net.c\" as net;"),
        "import c \"include/net.h\" with \"include/net.c\" as net;\n"
    );
}

TEST(Format, PublishedImportsKeepTheModifier) {
    EXPECT_EQ(format_text("pub   import std.core.option;"), "pub import std.core.option;\n");
}

TEST(Format, ReferencePatternsKeepTheirMode) {
    EXPECT_EQ(
        format_text("fn f(o: &Option<u8>) { match o { Some( & v)=>v, None=>0 } }"),
        "fn f(o: &Option<u8>) {\n"
        "    match o {\n"
        "        Some(&v) => v,\n"
        "        None => 0,\n"
        "    }\n"
        "}\n"
    );
}

TEST(Format, ItemsAreSeparatedByExactlyOneBlankLine) {
    EXPECT_EQ(
        format_text("fn a() {}\nfn b() {}\n\n\n\nfn c() {}"),
        "fn a() {}\n\nfn b() {}\n\nfn c() {}\n"
    );
}

TEST(Format, HeaderLinesKeepSingleBlankLines) {
    EXPECT_EQ(
        format_text("module m;\n\n\nimport a;\nimport b;\n\nimport c;\nfn f() {}"),
        "module m;\n\nimport a;\nimport b;\n\nimport c;\n\nfn f() {}\n"
    );
}

TEST(Format, StatementsKeepAtMostOneBlankLine) {
    EXPECT_EQ(
        format_text("fn f() {\n\n\n    a();\n    b();\n\n\n\n    c();\n\n}"),
        "fn f() {\n    a();\n    b();\n\n    c();\n}\n"
    );
}

TEST(Format, BlocksStayCompactWhenWrittenOnOneLine) {
    EXPECT_EQ(format_text("fn f() { return 1; }"), "fn f() { return 1; }\n");
    EXPECT_EQ(format_text("fn f() {\n return 1;\n}"), "fn f() {\n    return 1;\n}\n");
}

TEST(Format, MultiStatementBlocksExpand) {
    EXPECT_EQ(format_text("fn f() { a(); b(); }"), "fn f() {\n    a();\n    b();\n}\n");
}

TEST(Format, EmptyBlocksAreTight) {
    EXPECT_EQ(format_text("fn f() {\n}\nstruct S {\n}"), "fn f() {}\n\nstruct S {}\n");
}

TEST(Format, ElseJoinsTheClosingBrace) {
    EXPECT_EQ(
        format_text("fn f() { if a {\n b();\n}\nelse if c {\n d();\n}\nelse {\n e();\n} }"),
        "fn f() {\n    if a {\n        b();\n    } else if c {\n        d();\n    } else {\n"
        "        e();\n    }\n}\n"
    );
}

TEST(Format, BinaryOperatorsAreSpaced) {
    EXPECT_EQ(
        format_text("fn f(){let a=-b+!c*~d;x+=1;y<<=2;let r=a..b;let s=..b;}"),
        "fn f() {\n    let a = -b + !c * ~d;\n    x += 1;\n    y <<= 2;\n    let r = a..b;\n"
        "    let s = ..b;\n}\n"
    );
}

TEST(Format, ParenthesesAreKept) {
    EXPECT_EQ(format_text("fn f(){return (a+b)*(c-d);}"), "fn f() { return (a + b) * (c - d); }\n");
    EXPECT_EQ(format_text("fn f(){let x=((a));}"), "fn f() { let x = ((a)); }\n");
}

TEST(Format, BorrowsAndDereferences) {
    EXPECT_EQ(
        format_text("fn f(){let a= & x;let b=&mut  y;let c=&raw  mut z;let d=* p;let e=&&x;}"),
        "fn f() {\n    let a = &x;\n    let b = &mut y;\n    let c = &raw mut z;\n    let d = *p;\n"
        "    let e = &&x;\n}\n"
    );
}

TEST(Format, TypesAreFormatted) {
    EXPECT_EQ(
        format_text("fn f(a:&mut  Vec<Vec<i32> >,b:fn(i32)->raw<u8>,c:T[4][5]){}"),
        "fn f(a: &mut Vec<Vec<i32>>, b: fn(i32) -> raw<u8>, c: T[4][5]) {}\n"
    );
}

TEST(Format, GenericsAndBounds) {
    EXPECT_EQ(
        format_text("fn clamp<T:Ordered+Copy,U>(v:T)->T{return v;}"),
        "fn clamp<T: Ordered + Copy, U>(v: T) -> T { return v; }\n"
    );
}

TEST(Format, ReceiversAreFormatted) {
    EXPECT_EQ(
        format_text("struct S{fn a(& self){}fn b(&  mut self,x:i32){}fn c(self){}}"),
        "struct S { fn a(&self) {} fn b(&mut self, x: i32) {} fn c(self) {} }\n"
    );
}

TEST(Format, FunctionModifiersKeepTheirOrder) {
    EXPECT_EQ(
        format_text("pub  const   fn f(){}\nunsafe  fn g(){}\nstruct S{static   fn h(){}}"),
        "pub const fn f() {}\n\nunsafe fn g() {}\n\nstruct S { static fn h() {} }\n"
    );
}

TEST(Format, AttributesGoOnTheirOwnLines) {
    EXPECT_EQ(
        format_text("@repr(C)  @deprecated(\"old\") pub struct S{x:i32;}"),
        "@repr(C)\n@deprecated(\"old\")\npub struct S { x: i32; }\n"
    );
}

TEST(Format, ConfinedAttributeKeepsItsLine) {
    EXPECT_EQ(
        format_text("@confined  pub struct Handle<T>{index:usize;}"),
        "@confined\npub struct Handle<T> { index: usize; }\n"
    );
}

TEST(Format, ModuleAttributesStayBeforeTheDeclaration) {
    EXPECT_EQ(
        format_text("@reloadable   module shapes;\nfn f(){}"),
        "@reloadable\nmodule shapes;\n\nfn f() {}\n"
    );
}

TEST(Format, PermissiveModuleAttributeKeepsItsSemicolon) {
    EXPECT_EQ(
        format_text("module legacy;@permissive;fn f(){}"),
        "module legacy;\n@permissive;\n\nfn f() {}\n"
    );
}

TEST(Format, FieldAttributesAreKept) {
    EXPECT_EQ(
        format_text("struct S{@inline   pub a:i32;b:i32;}"),
        "struct S {\n    @inline\n    pub a: i32;\n    b: i32;\n}\n"
    );
}

TEST(Format, LetAttributesFollowTheInitializer) {
    EXPECT_EQ(
        format_text("fn f(){var f=open(p)  @manual;}"),
        "fn f() { var f = open(p) @manual; }\n"
    );
}

TEST(Format, StructuresKeepSourceShape) {
    EXPECT_EQ(
        format_text("struct P{x:i32;y:i32;}\nstruct Q {\n x:i32;\n y:i32;\n}"),
        "struct P { x: i32; y: i32; }\n\nstruct Q {\n    x: i32;\n    y: i32;\n}\n"
    );
}

TEST(Format, MethodsAreSeparatedWhenComplex) {
    EXPECT_EQ(
        format_text("struct S{fn a(){x();y();}\nfn b(){z();}\nfn c(){w();}}"),
        "struct S {\n    fn a() {\n        x();\n        y();\n    }\n\n    fn b() { z(); }\n"
        "    fn c() { w(); }\n}\n"
    );
}

TEST(Format, ConformanceUsesSpacedColon) {
    EXPECT_EQ(
        format_text("struct C:Drawable,Other<T>{}\nextend A:From<B>{}"),
        "struct C : Drawable, Other<T> {}\n\nextend A : From<B> {}\n"
    );
}

TEST(Format, GenericExtensionsKeepTheirParameters) {
    EXPECT_EQ(
        format_text("extend<T:Copy,U>Option<T>:Eq{}"),
        "extend<T: Copy, U> Option<T> : Eq {}\n"
    );
}

TEST(Format, EnumsFlattenOrBreak) {
    EXPECT_EQ(
        format_text("enum E{A,B(i32),C{x:i32,y:i32}}"),
        "enum E { A, B(i32), C { x: i32, y: i32 } }\n"
    );
    EXPECT_EQ(format_text("enum E{\nA,\nB,\n}"), "enum E {\n    A,\n    B,\n}\n");
}

TEST(Format, MatchArmsAreOnePerLine) {
    EXPECT_EQ(
        format_text("fn f(){return match n{0|1=>1,-1=>2,k if k>100=>3,_=>0};}"),
        "fn f() {\n    return match n {\n        0 | 1 => 1,\n        -1 => 2,\n"
        "        k if k > 100 => 3,\n        _ => 0,\n    };\n}\n"
    );
}

TEST(Format, MatchArmCommasAreCanonical) {
    EXPECT_EQ(
        format_text("fn f(){match x{A=>{a();},B=>{b();}C=>c()}}"),
        "fn f() {\n    match x {\n        A => { a(); }\n        B => { b(); }\n"
        "        C => c(),\n    }\n}\n"
    );
}

TEST(Format, PatternsAreFormatted) {
    EXPECT_EQ(
        format_text("fn f(){let Shape.Rect{w,h:k,..}=s;let Some(mut x)=y;let a.B=c;}"),
        "fn f() {\n    let Shape.Rect { w, h: k, .. } = s;\n    let Some(mut x) = y;\n    let a.B "
        "= c;\n}\n"
    );
}

TEST(Format, BlockArgumentsAreCompact) {
    EXPECT_EQ(
        format_text("fn f(){xs.filter(){it>0};fold(xs,0){acc,x=>acc+x};}"),
        "fn f() {\n    xs.filter() { it > 0 };\n    fold(xs, 0) { acc, x => acc + x };\n}\n"
    );
}

TEST(Format, MoveBlockArgumentsKeepTheModifier) {
    EXPECT_EQ(
        format_text("fn f(){xs.each()move{it+k};fold(xs,0)  move{acc,x=>acc+x};}"),
        "fn f() {\n    xs.each() move { it + k };\n    fold(xs, 0) move { acc, x => acc + x };\n}\n"
    );
}

TEST(Format, CallableBoundsKeepTheirName) {
    EXPECT_EQ(
        format_text("fn each<F:Fn(i32,i32)->bool>(f:F){}"),
        "fn each<F: Fn(i32, i32) -> bool>(f: F) {}\n"
    );
}

TEST(Format, BlockArgumentsExpandWhenLong) {
    EXPECT_EQ(
        format_text("fn f(){xs.each(){a,b=>\n foo(a);\n bar(b);\n};}"),
        "fn f() {\n    xs.each() { a, b =>\n        foo(a);\n        bar(b);\n    };\n}\n"
    );
}

TEST(Format, LoopsAndLabels) {
    EXPECT_EQ(
        format_text("fn f(){'o:for i in 0..10{loop{if i>3{break 'o;}continue;}}}"),
        "fn f() {\n    'o: for i in 0..10 {\n        loop {\n            if i > 3 { break 'o; }\n"
        "            continue;\n        }\n    }\n}\n"
    );
}

TEST(Format, DeferAndUnsafe) {
    EXPECT_EQ(
        format_text("fn f(){defer  g();errdefer{h();}let v=unsafe{*p};}"),
        "fn f() {\n    defer g();\n    errdefer { h(); }\n    let v = unsafe { *p };\n}\n"
    );
}

TEST(Format, StructLiteralsAndArrays) {
    EXPECT_EQ(
        format_text("fn f(){let a=P{x:1,y};let b=[1,2,3];}"),
        "fn f() {\n    let a = P { x: 1, y };\n    let b = [1, 2, 3];\n}\n"
    );
}

TEST(Format, ArrayRepeatLiterals) {
    EXPECT_EQ(
        format_text("fn f(){let a=[0u8;128];let b=[x;N+1];}"),
        "fn f() {\n    let a = [0u8; 128];\n    let b = [x; N + 1];\n}\n"
    );
}

TEST(Format, SlicesAndIndexing) {
    EXPECT_EQ(
        format_text("fn f(){let a=xs[1:2];let b=xs[:2];let c=xs[1:];let d=xs[i];}"),
        "fn f() {\n    let a = xs[1:2];\n    let b = xs[:2];\n    let c = xs[1:];\n    let d = "
        "xs[i];\n}\n"
    );
}

TEST(Format, CastsAndTry) {
    EXPECT_EQ(
        format_text("fn f(){let a=x as u8 as i64+1;let b=try g();}"),
        "fn f() {\n    let a = x as u8 as i64 + 1;\n    let b = try g();\n}\n"
    );
}

TEST(Format, TrailingSemicolonsOnBlockLikeStatementsArePreserved) {
    EXPECT_EQ(format_text("fn f(){if a{b();};}"), "fn f() { if a { b(); }; }\n");
}

TEST(Format, StraySemicolonsAreDropped) {
    EXPECT_EQ(format_text("fn f(){a();;;b();}"), "fn f() {\n    a();\n    b();\n}\n");
}

TEST(Format, CrLfBecomesLf) {
    EXPECT_EQ(format_text("fn f() {\r\n    a();\r\n}\r\n"), "fn f() {\n    a();\n}\n");
}

TEST(Format, FilesWithSyntaxErrorsAreRejected) {
    const auto result = try_format("fn f( {");
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), FormatError::ParseErrors);
}

TEST(Format, LexErrorsAreRejected) {
    const auto result = try_format("fn f() { let a = `; }");
    ASSERT_FALSE(result.has_value());
    EXPECT_EQ(result.error(), FormatError::ParseErrors);
}

}
