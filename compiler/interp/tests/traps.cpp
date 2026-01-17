#include "run_fixture.hpp"

namespace mosaic::interp {

namespace {

Executed trapping(const std::string& items, const std::string& body) {
    return Executed(items + "\nfn main() {\n" + body + "\n}\n");
}

void expect_trap(const Executed& program, const std::string& name, const std::string& message) {
    ASSERT_TRUE(program.compiled) << program.codes();
    EXPECT_EQ(program.outcome.halt, Halt::Trapped) << program.err;
    EXPECT_EQ(program.outcome.exit_code, exit_trap);
    EXPECT_NE(program.err.find("trap[" + name + "]: "), std::string::npos) << program.err;
    EXPECT_NE(program.err.find(message), std::string::npos) << program.err;
}

TEST(Traps, OverflowEdgesOfEveryCheckedOperator) {
    struct Case {
        const char* type;
        const char* lhs;
        const char* op;
        const char* rhs;
        const char* verb;
    };

    const Case cases[] = {
        {"i8", "127", "+", "1", "add"},
        {"i8", "-128", "-", "1", "subtract"},
        {"i16", "300", "*", "300", "multiply"},
        {"i32", "-2147483647 - 1", "/", "-1", "divide"},
        {"i32", "-2147483647 - 1", "%", "-1", "calculate the remainder"},
        {"u8", "0", "-", "1", "subtract"},
        {"u32", "4294967295", "+", "1", "add"},
        {"u64", "18446744073709551615", "*", "2", "multiply"},
        {"i64", "9223372036854775807", "+", "1", "add"},
        {"u16", "1", "<<", "16", "shift left"},
        {"i32", "1", ">>", "32", "shift right"},
    };

    for (const Case& item : cases) {
        const std::string type = item.type;
        std::string body = "let a: " + type + " = ";
        body += item.lhs;
        body += "; let b: " + type + " = ";
        body += item.rhs;
        body += "; print(1); print(a ";
        body += item.op;
        body += " b); print(2);";
        const Executed program = trapping("", body);

        expect_trap(program, "overflow", std::string("attempt to ") + item.verb);
        EXPECT_EQ(program.out, "1\n") << type << ' ' << item.op;
    }
}

TEST(Traps, EdgesJustInsideTheRangeDoNotTrap) {
    const Executed program = trapping(
        "",
        "let a: i8 = 126; print(a + 1); let b: u8 = 1; print(b - 1); let c: i64 = "
        "-9223372036854775807;"
        " print(c - 1); let d: u32 = 1; print(d << 31); let e: i32 = -2147483647 - 1; print(e / 1);"
    );

    ASSERT_TRUE(program.compiled) << program.codes();
    EXPECT_EQ(program.outcome.halt, Halt::Exited) << program.err;
    EXPECT_EQ(program.out, "127\n0\n-9223372036854775808\n2147483648\n-2147483648\n");
}

TEST(Traps, DivisionByZeroHasItsOwnMessage) {
    expect_trap(
        trapping("", "let z: i32 = 0; print(5 / z);"),
        "overflow",
        "attempt to divide by zero"
    );
    expect_trap(
        trapping("", "let z: u8 = 0; print(5 % z);"),
        "overflow",
        "attempt to calculate the remainder with a divisor of zero"
    );
}

TEST(Traps, NegatingTheMinimumTraps) {
    expect_trap(
        trapping("", "let m: i8 = -128; print(-m);"),
        "overflow",
        "attempt to subtract with overflow"
    );
}

TEST(Traps, NarrowingCastsCheckTheirRange) {
    expect_trap(
        trapping("", "let w: i64 = 40000; print(w as i16);"),
        "cast_range",
        "cast out of range"
    );
    expect_trap(
        trapping("", "let n: i32 = -1; print(n as u32);"),
        "cast_range",
        "cast out of range"
    );
    expect_trap(
        trapping("", "let w: u64 = 300; print(w as u8);"),
        "cast_range",
        "cast out of range"
    );
}

TEST(Traps, FloatToIntegerCastsRejectNanAndOutOfRange) {
    expect_trap(
        trapping("", "let f: f64 = 1.0e10; print(f as i32);"),
        "cast_range",
        "float value does not fit"
    );
    expect_trap(
        trapping("", "let z: f64 = 0.0; let n = z / z; print(n as i32);"),
        "cast_range",
        "float value does not fit"
    );
}

TEST(Traps, IntegerToCharRejectsSurrogates) {
    expect_trap(
        trapping("", "let s: u32 = 55296; print(s as char);"),
        "cast_range",
        "is not a valid Unicode scalar"
    );
}

TEST(Traps, IndexingChecksBothArraysAndSlices) {
    expect_trap(
        trapping("", "var a: i32[3] = [1, 2, 3]; let i: usize = 3; print(a[i]);"),
        "bounds_check",
        "index out of bounds"
    );
    expect_trap(
        trapping(
            "fn at(xs: slice<i32>, i: usize) -> i32 { return xs[i]; }",
            "var a: i32[3] = [1, 2, 3]; print(at(a[0:2], 2));"
        ),
        "bounds_check",
        "index out of bounds"
    );
}

TEST(Traps, SubslicesCheckBothEnds) {
    expect_trap(
        trapping(
            "",
            "var a: i32[3] = [1, 2, 3]; let h: usize = 4; let s = a[0:h]; print(s.length);"
        ),
        "slice_range",
        "slice range"
    );
    expect_trap(
        trapping(
            "",
            "var a: i32[3] = [1, 2, 3]; let l: usize = 2; let h: usize = 1;"
            " let s = a[l:h]; print(s.length);"
        ),
        "slice_range",
        "slice range"
    );
}

TEST(Traps, StringSlicesMustLandOnCharacterBoundaries) {
    expect_trap(
        trapping("", "let s = \"h\\u{e9}llo\"; let e: usize = 2; print(s[0:e]);"),
        "slice_range",
        "slice range"
    );
}

TEST(Traps, AssertAndUnreachable) {
    expect_trap(trapping("", "assert(1 > 2);"), "assert_failed", "assertion failed");
    expect_trap(
        trapping("fn f() -> i32 { unreachable(); }", "print(f());"),
        "unreachable",
        "entered unreachable code"
    );
}

TEST(Traps, ReportNamesTheTrappingStatement) {
    const Executed program = trapping("", "print(1);\nlet a: i32 = 2147483647;\nprint(a + 1);");

    expect_trap(program, "overflow", "attempt to add with overflow");
    EXPECT_NE(program.err.find("main.mos:6:7 (in main)"), std::string::npos) << program.err;
}

TEST(Traps, ReportPointsInsideTheCalleeAtTheTrap) {
    const Executed program =
        trapping("fn deep(a: i32) -> i32 {\n    return a * 1000000;\n}\n", "print(deep(5000));");

    expect_trap(program, "overflow", "attempt to multiply with overflow");
    EXPECT_NE(program.err.find("main.mos:3:12 (in deep)"), std::string::npos) << program.err;
}

TEST(Traps, DefersDoNotRunWhenTheProgramTraps) {
    const Executed program = trapping(
        "fn f(n: i32) -> i32 { defer print(99); return 10 / n; }",
        "print(f(5)); print(f(0));"
    );

    expect_trap(program, "overflow", "attempt to divide by zero");
    EXPECT_EQ(program.out, "99\n2\n");
}

TEST(Traps, OutputBeforeATrapIsKept) {
    const Executed program = trapping("", "print(1); print(2); assert(false); print(3);");

    expect_trap(program, "assert_failed", "assertion failed");
    EXPECT_EQ(program.out, "1\n2\n");
}

TEST(Traps, RunawayRecursionExhaustsTheStack) {
    const Executed program = trapping(
        "fn loop_forever(n: i32) -> i32 { return loop_forever(n + 1) + 1; }",
        "print(loop_forever(0));"
    );

    expect_trap(program, "stack_overflow", "exhausted");
}

TEST(Traps, StepLimitStopsRunawayLoops) {
    Options options;
    options.step_limit = 5000;

    const Executed program("fn main() { var n = 0; while true { n = n + 0; } }", options);

    ASSERT_TRUE(program.compiled) << program.codes();
    EXPECT_EQ(program.outcome.halt, Halt::Faulted);
    EXPECT_EQ(program.outcome.exit_code, exit_fault);
    EXPECT_NE(program.err.find("E-INTERP-STEP-LIMIT"), std::string::npos) << program.err;
}

TEST(Traps, UnsupportedMirIsAClearFaultNotUndefinedBehavior) {
    const Executed program(
        "fn apply<F: Fn(i32) -> i32>(x: i32, f: F) -> i32;"
        "fn early(x: i32) -> i32 { apply(x) { return 1; }; return x; }"
        "fn main() { print(early(1)); }",
        Options{},
        false
    );

    EXPECT_NE(program.codes().find("E-MIR-UNSUPPORTED"), std::string::npos);
    ASSERT_TRUE(program.ran);
    EXPECT_EQ(program.outcome.halt, Halt::Faulted);
    EXPECT_EQ(program.outcome.exit_code, exit_fault);
    EXPECT_NE(program.err.find("error[E-INTERP-"), std::string::npos) << program.err;
}

TEST(Traps, CallingABodylessFunctionIsAFault) {
    const Executed program("fn external(x: i32) -> i32;\nfn main() { print(external(1)); }");

    ASSERT_TRUE(program.compiled) << program.codes();
    EXPECT_EQ(program.outcome.halt, Halt::Faulted);
    EXPECT_NE(program.err.find("E-INTERP-NO-BODY"), std::string::npos) << program.err;
}

TEST(Traps, MissingMainIsReported) {
    const Executed program("fn helper() { print(1); }");

    ASSERT_TRUE(program.compiled) << program.codes();
    EXPECT_EQ(program.outcome.halt, Halt::Faulted);
    EXPECT_NE(program.err.find("E-INTERP-NO-MAIN"), std::string::npos) << program.err;
}

TEST(Traps, TraceListsEveryExecutedStep) {
    Options options;
    options.trace = true;

    const Executed program("fn main() { let a: i32 = 1; print(a + 1); }", options);

    ASSERT_TRUE(program.compiled) << program.codes();
    EXPECT_EQ(program.out, "2\n");
    EXPECT_NE(program.err.find("trace: main bb0.0 assign"), std::string::npos) << program.err;
    EXPECT_NE(program.err.find("checked"), std::string::npos) << program.err;
    EXPECT_NE(program.err.find("return"), std::string::npos) << program.err;
}

}

}
