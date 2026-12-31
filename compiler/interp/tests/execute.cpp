#include "run_fixture.hpp"

namespace mosaic::interp {

namespace {

std::string run_body(const std::string& items, const std::string& body) {
    return items + "\nfn main() {\n" + body + "\n}\n";
}

void expect_prints(const std::string& items, const std::string& body, const std::string& expected) {
    const Executed program(run_body(items, body));

    ASSERT_TRUE(program.compiled) << program.codes();
    EXPECT_EQ(program.outcome.halt, Halt::Exited) << program.err;
    EXPECT_EQ(program.outcome.exit_code, 0);
    EXPECT_EQ(program.out, expected);
}

TEST(Execute, IntegerArithmeticFollowsTheDeclaredWidth) {
    expect_prints(
        "",
        "let a: i32 = 7; let b: i32 = -3; print(a / b); print(a % b); print(a << 2);"
        " print(b >> 1); let x: u8 = 250; print(x + 5); print(~a);",
        "-2\n1\n28\n-2\n255\n-8\n"
    );
}

TEST(Execute, FloatArithmeticKeepsSinglePrecision) {
    expect_prints(
        "",
        "let h: f32 = 0.1; let f: f64 = 0.1; print(h + h); print(f + f);"
        " print(1.0 / 4.0); print(-2.5);",
        "0.2\n0.2\n0.25\n-2.5\n"
    );
}

TEST(Execute, FloatsAlwaysShowAFraction) {
    expect_prints("", "print(3.0); print(1.5e10);", "3.0\n1.5e+10\n");
}

TEST(Execute, BooleanAndCharacterValues) {
    expect_prints(
        "",
        "let c: char = 'z'; print(c == 'z'); print(c as u32); print(66 as char);"
        " print(true && !false);",
        "true\n122\nB\ntrue\n"
    );
}

TEST(Execute, WideIntegersRoundTrip) {
    expect_prints(
        "",
        "let big: u64 = 18446744073709551615; let low: i64 = -9223372036854775807;"
        " print(big); print(low - 1);",
        "18446744073709551615\n-9223372036854775808\n"
    );
}

TEST(Execute, NarrowingCastsKeepInRangeValues) {
    expect_prints(
        "",
        "let wide: i64 = -128; print(wide as i8); let u: u32 = 4000000000; print(u as u64);"
        " let f: f64 = 2.9; print(f as i32); print(-2.9 as i32);",
        "-128\n4000000000\n2\n-2\n"
    );
}

TEST(Execute, StructFieldsAcrossMixedAlignment) {
    expect_prints(
        "struct Mixed { a: u8; b: u64; c: u8; d: i16; }",
        "let m = Mixed { a: 1, b: 2, c: 3, d: -4 }; print(m.a); print(m.b); print(m.c); "
        "print(m.d);",
        "1\n2\n3\n-4\n"
    );
}

TEST(Execute, NestedStructsKeepIndependentFields) {
    expect_prints(
        "struct P { x: i32; y: i32; } struct L { a: P; b: P; }",
        "var l = L { a: P { x: 1, y: 2 }, b: P { x: 3, y: 4 } }; let before = l.a.x; l.a.x = 50;"
        " l.b.y = l.a.x + l.b.y; print(before); print(l.a.x); print(l.b.y); print(l.a.y);",
        "1\n50\n54\n2\n"
    );
}

TEST(Execute, EnumVariantsCarryTheirPayloads) {
    expect_prints(
        "enum S { Circle(i32), Rect { w: i32, h: i32 }, Empty }"
        " fn area(s: &S) -> i32 { return match s { S.Circle(r) => 3 * *r * *r,"
        " S.Rect { w, h } => *w * *h, S.Empty => 0 }; }",
        "let c = S.Circle(2); let r = S.Rect { w: 3, h: 5 }; let e = S.Empty;"
        " print(area(&c)); print(area(&r)); print(area(&e));",
        "12\n15\n0\n"
    );
}

TEST(Execute, MatchOnIntegersAlternativesAndGuards) {
    expect_prints(
        "fn classify(n: i32) -> i32 { return match n { 0 => 10, 1 | 2 => 20,"
        " x if x > 100 => 30, -5 => 50, _ => 40 }; }",
        "print(classify(0)); print(classify(2)); print(classify(101)); print(classify(-5));"
        " print(classify(9));",
        "10\n20\n30\n50\n40\n"
    );
}

TEST(Execute, OptionAndResultMatch) {
    expect_prints(
        "fn half(n: i32) -> Option<i32> { if n % 2 == 0 { return Some(n / 2); } return None; }",
        "print(match half(8) { Some(v) => v, None => -1 });"
        " print(match half(7) { Some(v) => v, None => -1 });",
        "4\n-1\n"
    );
}

TEST(Execute, SlicesViewTheArrayTheyWereCutFrom) {
    expect_prints(
        "fn second(xs: slice<i32>) -> i32 { return xs[1]; }",
        "var arr: i32[4] = [1, 2, 3, 4]; arr[2] = 30; let mid = arr[1:4]; print(mid.length);"
        " print(mid[1]); print(second(mid)); print(second(mid[1:3])); print(arr.length);",
        "3\n30\n30\n4\n4\n"
    );
}

TEST(Execute, ForLoopsOverRangesAndSequences) {
    expect_prints(
        "",
        "var arr: i32[3] = [5, 6, 7]; var t = 0; for x in arr[0:3] { t += x; }"
        " for i in 0..4 { t += i; } print(t);",
        "24\n"
    );
}

TEST(Execute, LoopControlFlow) {
    expect_prints(
        "",
        "var i = 0; var acc = 0; while i < 10 { i += 1; if i == 3 { continue; }"
        " if i == 8 { break; } acc += i; } print(acc);"
        " let found = loop { i += 1; if i > 20 { break i; } }; print(found);",
        "25\n21\n"
    );
}

TEST(Execute, ArrayRepeatBuildsArraysAndEvaluatesValueOnce) {
    expect_prints(
        "const N: usize = 4;\n"
        "const fn twice(x: usize) -> usize { return x * 2; }\n"
        "fn next(counter: &mut i32) -> i32 { *counter += 1; return *counter; }\n",
        "let zeros: u8[8] = [0u8; 8]; var sum = 0;"
        " for i in 0..8 { sum += zeros[i] as i32; } print(sum);"
        " let filled: u32[N] = [3u32; N]; print(filled[0]); print(filled[3]);"
        " let scaled = [9u8; twice(2)]; print(scaled[3]);"
        " let nested: u16[2][3] = [[1u16, 2u16]; 3]; print(nested[2][1]);"
        " var calls = 0; let counted: i32[3] = [next(&mut calls); 3];"
        " print(calls); print(counted[0] + counted[2]);"
        " let empty: u8[0] = [7u8; 0]; print(empty.length);",
        "0\n3\n3\n9\n2\n1\n2\n0\n"
    );
}

TEST(Execute, StringsCompareAndSlice) {
    expect_prints(
        "",
        "let s = \"hello\"; print(s.len()); print(s == \"hello\"); print(s != \"help\");"
        " print(\"abc\" < \"abd\"); print(\"b\" > \"abc\"); print(s[1:3]); print(s[2:2].len());",
        "5\ntrue\ntrue\ntrue\ntrue\nel\n0\n"
    );
}

TEST(Execute, StringsKeepMultibyteCharactersWhole) {
    expect_prints(
        "",
        "let s = \"h\\u{e9}llo\"; print(s.len()); print(s[0:3]); print('\\u{e9}');",
        "6\nh\xC3\xA9\n\xC3\xA9\n"
    );
}

TEST(Execute, RecursionUsesFreshFrames) {
    expect_prints(
        "fn fib(n: i32) -> i32 { if n < 2 { return n; } return fib(n - 1) + fib(n - 2); }",
        "print(fib(20));",
        "6765\n"
    );
}

TEST(Execute, MethodsMutateThroughReceivers) {
    expect_prints(
        "struct C { n: i32; fn add(&mut self, by: i32) { self.n = self.n + by; }"
        " fn get(&self) -> i32 { return self.n; } }",
        "var c = C { n: 1 }; c.add(4); c.add(5); print(c.get());",
        "10\n"
    );
}

TEST(Execute, FunctionPointersCallThroughValues) {
    expect_prints(
        "fn twice(x: i32) -> i32 { return x * 2; } fn thrice(x: i32) -> i32 { return x * 3; }"
        " fn run(f: fn(i32) -> i32, v: i32) -> i32 { return f(v); }",
        "print(run(twice, 5)); print(run(thrice, 5)); let f = twice; print(f(8));",
        "10\n15\n16\n"
    );
}

TEST(Execute, GenericFunctionsRunPerInstantiation) {
    expect_prints(
        "fn clamp<T: Ordered>(v: T, lo: T, hi: T) -> T { if v < lo { return lo; }"
        " if v > hi { return hi; } return v; }",
        "print(clamp(15, 0, 10)); print(clamp(-5, 0, 10)); print(clamp(2.5, 0.5, 1.5));"
        " print(clamp(7 as u8, 1, 9));",
        "10\n0\n1.5\n7\n"
    );
}

TEST(Execute, GenericStructsAndInterfaceDispatch) {
    expect_prints(
        "interface Named { fn name(&self) -> string_view; } struct Dog { age: i32; }"
        " extend Dog : Named { fn name(&self) -> string_view { return \"dog\"; } }"
        " fn show<N: Named>(n: &N) { print(n.name()); }"
        " struct Box<T: Copy> { value: T; fn get(&self) -> T { return self.value; } }",
        "let d = Dog { age: 1 }; show(&d); let b = Box { value: 41 }; print(b.get() + 1);"
        " let s = Box { value: \"boxed\" }; print(s.get());",
        "dog\n42\nboxed\n"
    );
}

TEST(Execute, ConstantsEvaluateOnceAndShareValue) {
    expect_prints(
        "const BASE: i32 = 40 + 2; const NAME: string_view = \"const\";",
        "print(BASE); print(BASE + 1); print(NAME);",
        "42\n43\nconst\n"
    );
}

TEST(Execute, PrintJoinsArgumentsWithSpaces) {
    expect_prints("", "print(1, \"two\", 'c', true, 2.5);", "1 two c true 2.5\n");
}

TEST(Execute, CallLocationBuiltinsDescribeTheCallSite) {
    expect_prints(
        "fn where_am_i() -> u32 { return src_line(); }",
        "print(src_func()); print(where_am_i()); print(src_file());",
        "main\n2\nmain.mos\n"
    );
}

TEST(Execute, MainReturnValueBecomesTheExitCode) {
    const Executed program("fn main() -> i32 { return 7; }");

    ASSERT_TRUE(program.compiled) << program.codes();
    EXPECT_EQ(program.outcome.exit_code, 7);
    EXPECT_EQ(program.outcome.halt, Halt::Exited);
}

TEST(Execute, MainReturningAnErrorExitsWithFailure) {
    const Executed program(
        "enum E { Bad } fn step() -> Result<void, E> { return Err(E.Bad); }"
        " fn main() -> Result<void, E> { try step(); return Ok(); }"
    );

    ASSERT_TRUE(program.compiled) << program.codes();
    EXPECT_EQ(program.outcome.exit_code, exit_main_error);
    EXPECT_NE(program.err.find("main"), std::string::npos);
}

TEST(Execute, RunsAreDeterministic) {
    const std::string text = run_body(
        "fn f(n: i32) -> i32 { if n == 0 { return 0; } return n + f(n - 1); }",
        "print(f(100));"
    );
    const Executed first(text);
    const Executed second(text);

    ASSERT_TRUE(first.compiled) << first.codes();
    EXPECT_EQ(first.out, second.out);
    EXPECT_EQ(first.outcome.steps, second.outcome.steps);
}

}

TEST(Execute, DefaultBindingsThroughReferencesBorrow) {
    expect_prints(
        "struct Name { size: i32; }"
        " enum Value { Text(Name), Number(i32) }"
        " fn bump(value: &mut Value) { match value { Value.Text(name) => name.size += 1, _ => {} } "
        "}"
        " fn length_of(value: Option<&Value>) -> i32 {"
        " return match value { Some(Value.Text(name)) => name.size, _ => 0 }; }"
        " struct Pair { left: i32; right: i32; }"
        " fn total(pair: &Pair) -> i32 {"
        " return match pair { Pair { left, right } => *left + *right }; }",
        "var value = Value.Text(Name { size: 4 });"
        " print(length_of(Some(&value)));"
        " bump(&mut value);"
        " print(length_of(Some(&value)));"
        " let pair = Pair { left: 2, right: 3 };"
        " print(total(&pair));",
        "4\n5\n5\n"
    );
}

}
