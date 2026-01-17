#include "run_fixture.hpp"

namespace mosaic::interp {

namespace {

constexpr const char* preamble =
    "enum IoError { NotFound, Full }\n"
    "enum AppError { Io(IoError), Other }\n"
    "extend AppError : From<IoError> {\n"
    "    static fn from(e: IoError) -> AppError { return AppError.Io(e); }\n"
    "}\n"
    "fn log(message: string_view) { print(message); }\n"
    "fn open(ok: bool) -> Result<i32, IoError> {\n"
    "    if ok { return Ok(7); }\n"
    "    return Err(IoError.NotFound);\n"
    "}\n"
    "struct Guard {\n"
    "    id: i32;\n"
    "    pub fn drop(&mut self) { print(self.id); }\n"
    "}\n";

void expect_output(const std::string& body, const std::string& expected) {
    const Executed program(std::string(preamble) + body);

    ASSERT_TRUE(program.compiled) << program.codes();
    EXPECT_EQ(program.outcome.halt, Halt::Exited) << program.err;
    EXPECT_EQ(program.out, expected);
}

TEST(Cleanup, DefersRunInReverseOrderOnNormalExit) {
    expect_output(
        "fn f() { defer log(\"a\"); defer log(\"b\"); defer { log(\"c\"); } log(\"body\"); }"
        "fn main() { f(); }",
        "body\nc\nb\na\n"
    );
}

TEST(Cleanup, ErrdeferSkippedOnSuccessAndRunOnFailure) {
    const std::string items = "fn work(fail: bool) -> Result<i32, IoError> {"
                              "    defer log(\"always\");"
                              "    errdefer log(\"undo\");"
                              "    let v = try open(!fail);"
                              "    return Ok(v);"
                              "}";

    expect_output(
        items + "fn main() { let a = work(false); log(\"-\"); let b = work(true); }",
        "always\n-\nundo\nalways\n"
    );
}

TEST(Cleanup, ErrdeferOnlyCoversWhatWasRegisteredBeforeTheFailure) {
    expect_output(
        "fn work() -> Result<i32, IoError> {"
        "    errdefer log(\"first\");"
        "    let a = try open(true);"
        "    let b = try open(false);"
        "    errdefer log(\"second\");"
        "    return Ok(a + b);"
        "}"
        "fn main() { let r = work(); }",
        "first\n"
    );
}

TEST(Cleanup, DefersRunOnEveryLoopExit) {
    expect_output(
        "fn main() { var n = 0; while n < 4 { defer log(\"tick\"); n += 1;"
        " if n == 2 { continue; } if n == 3 { break; } log(\"body\"); } log(\"after\"); }",
        "body\ntick\ntick\ntick\nafter\n"
    );
}

TEST(Cleanup, ArgumentsAreCapturedAtRegistrationTime) {
    expect_output(
        "fn show(v: i32) { print(v); }"
        "fn main() { var x = 1; defer show(x); x = 2; print(x); }",
        "2\n1\n"
    );
}

TEST(Cleanup, TryConvertsErrorsThroughFrom) {
    expect_output(
        "fn convert(ok: bool) -> Result<i32, AppError> { let v = try open(ok); return Ok(v + 1); }"
        "fn main() { print(match convert(true) { Ok(v) => v, Err(e) => -1 });"
        " print(match convert(false) { Ok(v) => v, Err(e) => match e { AppError.Io(io) => -2,"
        " AppError.Other => -3 } }); }",
        "8\n-2\n"
    );
}

TEST(Cleanup, DropRunsInReverseDeclarationOrder) {
    expect_output(
        "fn main() { let a = Guard { id: 1 }; let b = Guard { id: 2 }; log(\"scope\"); }",
        "scope\n2\n1\n"
    );
}

TEST(Cleanup, MovedValuesAreNotDroppedByTheirOldOwner) {
    expect_output(
        "fn take(g: Guard) { print(100 + g.id); }"
        "fn main() { let a = Guard { id: 1 }; take(a); log(\"after\"); }",
        "101\n1\nafter\n"
    );
}

TEST(Cleanup, NestedScopesDropBeforeOuterOnes) {
    expect_output(
        "fn main() { let a = Guard { id: 1 }; { let b = Guard { id: 2 }; log(\"inner\"); }"
        " log(\"outer\"); }",
        "inner\n2\nouter\n1\n"
    );
}

TEST(Cleanup, DefersAndDropsInterleaveByRegistration) {
    expect_output(
        "fn main() { let a = Guard { id: 1 }; defer log(\"d\"); let b = Guard { id: 2 }; }",
        "2\nd\n1\n"
    );
}

}

}
