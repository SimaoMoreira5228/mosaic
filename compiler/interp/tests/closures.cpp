#include "run_fixture.hpp"

namespace mosaic::interp {

namespace {

void expect_output(const std::string& body, const std::string& expected) {
    const Executed program(body);

    ASSERT_TRUE(program.compiled) << program.codes();
    EXPECT_EQ(program.outcome.halt, Halt::Exited) << program.err;
    EXPECT_EQ(program.out, expected);
}

TEST(Closures, CapturedVariablesAreSharedByReference) {
    expect_output(
        "fn apply<F: Fn(i32) -> i32>(x: i32, f: F) -> i32 { return f(x); }"
        "fn main() { var count = 0; apply(5) { count = count + it; it };"
        " apply(6) { count = count + it; it }; print(count); }",
        "11\n"
    );
}

TEST(Closures, MoveClosuresCopyTheirCaptures) {
    expect_output(
        "fn apply<F: Fn(i32) -> i32>(x: i32, f: F) -> i32 { return f(x); }"
        "fn main() { var base = 10; let r = apply(1) move { it + base }; base = 99;"
        " print(r); print(base); }",
        "11\n99\n"
    );
}

TEST(Closures, NestedBlocksSeeBothScopes) {
    expect_output(
        "fn apply<F: Fn(i32) -> i32>(x: i32, f: F) -> i32 { return f(x); }"
        "fn nested(a: i32, b: i32) -> i32 { return apply(a) { apply(it) { it + a + b } }; }"
        "fn main() { print(nested(1, 2)); print(nested(10, 20)); }",
        "4\n40\n"
    );
}

TEST(Closures, ClosuresInsideGenericFunctionsKeepTheirTypes) {
    expect_output(
        "fn apply<F: Fn(i32) -> i32>(x: i32, f: F) -> i32 { return f(x); }"
        "fn pick<T: Copy>(a: T, b: T, first: bool) -> T { if first { return a; } return b; }"
        "fn through<T: Copy>(a: T, b: T) -> T { var chosen = pick(a, b, false);"
        " apply(1) { it }; return chosen; }"
        "fn main() { print(through(1, 2)); print(through(1.5, 2.5)); }",
        "2\n2.5\n"
    );
}

TEST(Closures, BlocksMutateStructsThroughReferences) {
    expect_output(
        "fn apply<F: Fn(i32) -> i32>(x: i32, f: F) -> i32 { return f(x); }"
        "struct Counter { total: i32; pub fn bump(&mut self, by: i32) { self.total = self.total + "
        "by; } }"
        "fn drive(c: &mut Counter) { apply(1) { c.bump(it); it }; apply(5) { c.bump(it); it }; }"
        "fn main() { var c = Counter { total: 0 }; drive(&mut c); print(c.total); }",
        "6\n"
    );
}

}

}
