#include <gtest/gtest.h>

#include "check_fixture.hpp"

namespace mosaic::sema {

TEST(Control, IfConditionMustBeBool) {
    expect_ok("fn f(a: bool) { if a { } }");
    expect_errors("fn f(a: i32) { if a { } }", {"E-TYPE-MISMATCH"});
    expect_ok("fn f(a: i32) { if a > 1 { } else { } }");
}

TEST(Control, IfBranchesMustAgree) {
    const Checked checked("fn f(c: bool) { let x = if c { 1u8 } else { 2 }; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "u8");
    expect_errors("fn f(c: bool) { let x = if c { 1 } else { true }; }", {"E-TYPE-MISMATCH"});
}

TEST(Control, IfElseIfChains) {
    expect_ok(
        "fn f(a: i32) -> u8 { if a < 0 { return 0; } else if a < 10 { return 1; } else { return 2; "
        "} }"
    );
}

TEST(Control, IfWithoutElseIsVoid) {
    const Checked checked("fn f(c: bool) { let x = if c { }; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "void");
}

TEST(Control, NeverBranchesTakeTheOtherType) {
    const Checked checked(
        "fn f(c: bool) -> i32 { let x = if c { 5 } else { return 1; }; return x; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "i32");
}

TEST(Control, BothBranchesReturnSatisfiesTheFunction) {
    expect_ok("fn f(c: bool) -> i32 { if c { return 1; } else { return 2; } }");
}

TEST(Control, IfLetBindsPayload) {
    const Checked checked(
        "fn f(o: Option<u8>) -> u8 { if let Some(v) = o { return v; } return 0; }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("v"), "u8");
}

TEST(Control, IfLetPatternMustMatchScrutinee) {
    expect_errors("fn f(o: Option<u8>) { if let Ok(v) = o { } }", {"E-TYPE-MISMATCH"});
}

TEST(Control, WhileConditionAndBody) {
    expect_ok("fn f() { var i = 0; while i < 10 { i += 1; } }");
    expect_errors("fn f() { var i = 0; while i { i += 1; } }", {"E-TYPE-MISMATCH"});
}

TEST(Control, WhileLet) {
    expect_ok("fn f(o: Option<u8>) { while let Some(x) = o { let y = x + 1; } }");
}

TEST(Control, LoopBreakWithValue) {
    const Checked checked("fn f() { let x = loop { break 5u8; }; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "u8");
}

TEST(Control, LoopBreakValuesMustAgree) {
    expect_errors(
        "fn f() { let x = loop { if true { break 1; } break true; }; }",
        {"E-TYPE-MISMATCH"}
    );
}

TEST(Control, LoopWithoutBreakDiverges) {
    expect_ok("fn f() -> i32 { loop { } }");
}

TEST(Control, BreakWithoutValueIsVoid) {
    const Checked checked("fn f() { let x = loop { break; }; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "void");
}

TEST(Control, BreakValueOnlyInLoop) {
    expect_errors("fn f() { while true { break 1; } }", {"E-TYPE-JUMP"});
    expect_errors("fn f() { for i in 0..3 { break 1; } }", {"E-TYPE-JUMP"});
}

TEST(Control, BreakAndContinueNeedALoop) {
    expect_errors("fn f() { break; }", {"E-TYPE-JUMP"});
    expect_errors("fn f() { continue; }", {"E-TYPE-JUMP"});
    expect_ok("fn f() { while true { continue; } }");
}

TEST(Control, LabeledJumps) {
    expect_ok("fn f() { 'outer: while true { while true { break 'outer; } } }");
    expect_errors("fn f() { while true { break 'missing; } }", {"E-TYPE-JUMP"});
}

TEST(Control, ForOverRange) {
    const Checked checked("fn f() { for i in 0..10 { let x = i; } }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("i"), "i32");
}

TEST(Control, ForRangeTypeFollowsBounds) {
    const Checked checked("fn f(n: usize) { for i in 0..n { let x = i; } }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("i"), "usize");
}

TEST(Control, ForRangeBoundsMustAgree) {
    expect_errors("fn f(n: usize, m: u8) { for i in n..m { } }", {"E-TYPE-MISMATCH"});
    expect_errors("fn f(a: f32) { for i in 0.0..a { } }", {"E-TYPE-MISMATCH"});
}

TEST(Control, ForOverSlicesAndArrays) {
    const Checked checked(
        "fn f(s: slice<u8>, a: i16[3], m: slice_mut<u32>) { for x in s { } for y in a { } for z in "
        "m { } }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "u8");
    EXPECT_EQ(checked.binding_type("y"), "i16");
    EXPECT_EQ(checked.binding_type("z"), "u32");
}

TEST(Control, ForOverUnknownIterablesIsSilent) {
    expect_ok("fn f(v: Vec<i32>) { for x in v { let y = x + 1; } }");
}

namespace {

const char* iteration_prelude =
    "interface Iterator<Item> { fn next(&mut self) -> Option<Item>; }\n"
    "struct Bag<T> { data: raw<T>; length: usize;\n"
    "    pub fn as_slice(&self) -> slice<T>;\n"
    "    pub fn as_slice_mut(&mut self) -> slice_mut<T>;\n"
    "}\n"
    "struct Countdown : Iterator<u16> { left: u16; pub fn next(&mut self) -> Option<u16>; }\n"
    "struct Plain { size: usize; }\n";

}

TEST(Control, ForOverReferencesToCollectionsYieldsReferences) {
    const Checked checked(
        std::string(iteration_prelude) +
        "fn f(a: &Bag<u8>, b: &mut Bag<u32>) { for x in a { } for y in b { } }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "&u8");
    EXPECT_EQ(checked.binding_type("y"), "&mut u32");
}

TEST(Control, UnrelatedIteratorInterfaceIsNotIterable) {
    expect_errors(
        std::string(iteration_prelude) + "fn f(c: Countdown) { for x in c { } }",
        {"E-TYPE-NOT-ITERABLE"}
    );
}

TEST(Control, InvalidCollectionViewMethodsAreRejected) {
    expect_errors(
        "struct Bag { fn as_slice(&self) -> u64; }\n"
        "fn f(b: &Bag) { for x in b { } }",
        {"E-TYPE-NOT-ITERABLE"}
    );
    expect_errors(
        "struct Bag { fn as_slice(&self, n: u64) -> slice<u64>; }\n"
        "fn f(b: &Bag) { for x in b { } }",
        {"E-TYPE-NOT-ITERABLE"}
    );
}

TEST(Control, ForOverValuesWithoutAnIteratorIsRejected) {
    expect_errors(
        std::string(iteration_prelude) + "fn f(p: Plain) { for x in p { } }",
        {"E-TYPE-NOT-ITERABLE"}
    );
    expect_errors(
        std::string(iteration_prelude) + "fn f(p: &Plain) { for x in p { } }",
        {"E-TYPE-NOT-ITERABLE"}
    );
    expect_errors(
        std::string(iteration_prelude) + "fn f<T>(p: T) { for x in p { } }",
        {"E-TYPE-NOT-ITERABLE"}
    );
}

TEST(Control, UsingRangeIndexInIndexAsSlice) {
    expect_ok("fn f(i: usize, a: u8[8]) { for j in i..8 { let x = a[j]; } }");
}

TEST(Control, ReturnTypeInsideLoops) {
    expect_ok("fn f() -> u8 { loop { return 1; } }");
    expect_errors("fn f() -> u8 { loop { return true; } }", {"E-TYPE-MISMATCH"});
}

TEST(Control, BlockValues) {
    const Checked checked("fn f() { let x = { let a = 1u8; a + 1 }; }");

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("x"), "u8");
}

TEST(Control, StatementsAfterReturnStillChecked) {
    expect_errors("fn f() -> i32 { return 1; let x: bool = 1; }", {"E-TYPE-MISMATCH"});
}

TEST(Try, PropagatesMatchingError) {
    const Checked checked(
        "enum E { Bad }\nfn read() -> Result<u8, E>;\n"
        "fn f() -> Result<u16, E> { let v = try read(); return Ok(1); }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("v"), "u8");
}

TEST(Try, ErrorTypeMismatchIsReported) {
    expect_errors(
        "enum E { Bad }\nenum G { Worse }\nfn read() -> Result<u8, E>;\n"
        "fn f() -> Result<u8, G> { let v = try read(); return Ok(v); }",
        {"E-TYPE-TRY-ERROR"}
    );
}

namespace {

const char* conversion_prelude = "enum IoError { NotFound }\n"
                                 "enum ParseError { Bad }\n"
                                 "enum AppError { Io(IoError), Parse(ParseError) }\n"
                                 "fn read() -> Result<u8, IoError>;\n"
                                 "fn parse() -> Result<u8, ParseError>;\n";

const char* from_io = "extend AppError : From<IoError> {\n"
                      "    static fn from(e: IoError) -> AppError { return AppError.Io(e); }\n"
                      "}\n";

}

TEST(Try, ConvertsErrorsThroughFrom) {
    const Checked checked(
        std::string(conversion_prelude) + from_io +
        "fn f() -> Result<u8, AppError> { let v = try read(); return Ok(v); }"
    );

    expect_ok(checked);
    EXPECT_EQ(checked.binding_type("v"), "u8");
}

TEST(Try, ManyConversionsCoexistOnOneType) {
    const Checked checked(
        std::string(conversion_prelude) + from_io +
        "extend AppError : From<ParseError> {\n"
        "    static fn from(e: ParseError) -> AppError { return AppError.Parse(e); }\n"
        "}\n"
        "fn f() -> Result<u8, AppError> {\n"
        "    let a = try read();\n"
        "    let b = try parse();\n"
        "    return Ok(a);\n"
        "}"
    );

    expect_ok(checked);
}

TEST(Try, OrdinaryDuplicateMethodsStillCollide) {
    expect_errors(
        std::string(conversion_prelude) +
            "extend AppError { static fn make() -> AppError { return "
            "AppError.Io(IoError.NotFound); } }\n"
            "extend AppError { static fn make() -> AppError { return "
            "AppError.Io(IoError.NotFound); } }\n",
        {"E-RESOLVE-DUPLICATE"}
    );
}

TEST(Try, EachSourceNeedsItsOwnConversion) {
    expect_errors(
        std::string(conversion_prelude) + from_io +
            "fn f() -> Result<u8, AppError> { let v = try parse(); return Ok(v); }",
        {"E-TYPE-TRY-ERROR"}
    );
}

TEST(Try, MissingConversionNamesTheExtension) {
    const Checked checked(
        std::string(conversion_prelude) +
        "fn f() -> Result<u8, AppError> { let v = try read(); return Ok(v); }"
    );

    ASSERT_EQ(checked.codes(), errors({"E-TYPE-TRY-ERROR"}));
    EXPECT_NE(checked.messages()[0].find("extend AppError : From<IoError>"), std::string::npos);
}

TEST(Try, ConversionAppliesToTheTargetTypeOnly) {
    expect_errors(
        std::string(conversion_prelude) +
            "extend ParseError : From<IoError> {\n"
            "    static fn from(e: IoError) -> ParseError { return ParseError.Bad; }\n"
            "}\n"
            "fn f() -> Result<u8, AppError> { let v = try read(); return Ok(v); }",
        {"E-TYPE-TRY-ERROR"}
    );
}

TEST(Try, StructsConformInline) {
    expect_ok(
        std::string(conversion_prelude) +
        "struct Report : From<IoError> {\n"
        "    code: i32;\n"
        "    static fn from(e: IoError) -> Report { return Report { code: 1 }; }\n"
        "}\n"
        "fn f() -> Result<u8, Report> { let v = try read(); return Ok(v); }"
    );
}

TEST(Try, FromNeedsItsMethod) {
    expect_errors(
        std::string(conversion_prelude) + "extend AppError : From<IoError> {}\n",
        {"E-TYPE-INTERFACE-MISSING"}
    );
}

TEST(Try, FromMethodMustMatchTheConversion) {
    expect_errors(
        std::string(conversion_prelude) +
            "extend AppError : From<IoError> {\n"
            "    static fn from(e: ParseError) -> AppError { return AppError.Parse(e); }\n"
            "}\n",
        {"E-TYPE-INTERFACE-MISMATCH"}
    );
    expect_errors(
        std::string(conversion_prelude) +
            "extend AppError : From<IoError> {\n"
            "    static fn from(e: IoError) -> IoError { return e; }\n"
            "}\n",
        {"E-TYPE-INTERFACE-MISMATCH"}
    );
}

TEST(Try, FromTakesOneTypeArgument) {
    expect_errors(
        std::string(conversion_prelude) + "extend AppError : From<IoError, ParseError> {}\n",
        {"E-TYPE-GENERIC-ARITY"}
    );
}

TEST(Try, OptionPropagationIgnoresConversions) {
    expect_errors(
        std::string(conversion_prelude) + from_io +
            "fn find() -> Option<u8>;\nfn f() -> Result<u8, AppError> { let v = try find(); "
            "return Ok(v); }",
        {"E-TYPE-TRY-ERROR"}
    );
}

TEST(Try, FunctionMustReturnResult) {
    expect_errors(
        "enum E { Bad }\nfn read() -> Result<u8, E>;\nfn f() -> u8 { let v = try read(); return v; "
        "}",
        {"E-TYPE-TRY-ERROR"}
    );
    expect_errors(
        "enum E { Bad }\nfn read() -> Result<u8, E>;\nfn f() { let v = try read(); }",
        {"E-TYPE-TRY-ERROR"}
    );
}

TEST(Try, OperandMustBeResultOrOption) {
    expect_errors(
        "fn f() -> Result<u8, bool> { let v = try 5; return Ok(1); }",
        {"E-TYPE-TRY-ERROR"}
    );
}

TEST(Try, OptionPropagation) {
    expect_ok(
        "fn find() -> Option<u8>;\nfn f() -> Option<u8> { let v = try find(); return Some(v); }"
    );
    expect_errors(
        "fn find() -> Option<u8>;\nfn f() -> Result<u8, bool> { let v = try find(); return Ok(v); "
        "}",
        {"E-TYPE-TRY-ERROR"}
    );
}

TEST(Try, ResultOfVoid) {
    expect_ok(
        "enum E { Bad }\nfn step() -> Result<void, E>;\n"
        "fn f() -> Result<void, E> { try step(); return Ok(); }"
    );
}

TEST(Try, OkWithoutValueNeedsVoid) {
    expect_errors("enum E { Bad }\nfn f() -> Result<u8, E> { return Ok(); }", {"E-TYPE-MISMATCH"});
}

TEST(UnusedResult, WarnsOnDiscardedResults) {
    const Checked checked("enum E { Bad }\nfn step() -> Result<void, E>;\nfn f() { step(); }");

    EXPECT_TRUE(checked.codes().empty());
    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-UNUSED-RESULT"}));
}

TEST(UnusedResult, BoundOrPropagatedResultsAreFine) {
    const Checked checked(
        "enum E { Bad }\nfn step() -> Result<void, E>;\n"
        "fn f() -> Result<void, E> { let r = step(); try step(); return step(); }"
    );

    expect_ok(checked);
    EXPECT_TRUE(checked.warnings().empty());
}

TEST(UnusedResult, WarnsOnMethodCalls) {
    const Checked checked(
        "enum E { Bad }\nstruct S { fn go(&self) -> Result<u8, E>; }\nfn f(s: S) { s.go(); }"
    );

    EXPECT_EQ(checked.warnings(), errors({"W-TYPE-UNUSED-RESULT"}));
}

TEST(UnusedResult, OrdinaryValuesDoNotWarn) {
    const Checked checked("fn g() -> i32 { return 1; }\nfn f() { g(); }");

    expect_ok(checked);
    EXPECT_TRUE(checked.warnings().empty());
}

}
