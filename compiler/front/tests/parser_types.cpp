#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "parse_fixture.hpp"

namespace mosaic::front {

TEST(ParserTypes, PathsAndGenerics) {
    EXPECT_EQ(type_dump("i32"), "i32");
    EXPECT_EQ(type_dump("std.math.Vec2"), "std.math.Vec2");
    EXPECT_EQ(type_dump("Vec<i32>"), "Vec<i32>");
    EXPECT_EQ(type_dump("Result<void, ReadError>"), "Result<void,ReadError>");
    EXPECT_EQ(type_dump("slice<u8>"), "slice<u8>");
}

TEST(ParserTypes, TupleTypesDesugarToBuiltinGenerics) {
    EXPECT_EQ(type_dump("(i32, bool)"), "(,)<i32,bool>");
    EXPECT_EQ(type_dump("(i32, (u8, u8), &T)"), "(,,)<i32,(,)<u8,u8>,(& T)>");
    EXPECT_EQ(type_dump("Result<void, (Database, DbError)>"), "Result<void,(,)<Database,DbError>>");
    EXPECT_FALSE(parse_source("fn t(x: (i32,)) {}").ok());
}

TEST(ParserTypes, ReferenceTypes) {
    EXPECT_EQ(type_dump("&T"), "(& T)");
    EXPECT_EQ(type_dump("&mut T"), "(&mut T)");
    EXPECT_EQ(type_dump("&mut Vec<i32>"), "(&mut Vec<i32>)");
}

TEST(ParserTypes, DoubleAmpersandSplitsIntoNestedReferences) {
    EXPECT_EQ(type_dump("&&T"), "(& (& T))");
    EXPECT_EQ(type_dump("&&mut T"), "(& (&mut T))");
}

TEST(ParserTypes, RawPointerTypes) {
    EXPECT_EQ(type_dump("raw<u8>"), "(raw u8)");
    EXPECT_EQ(type_dump("raw<raw<u8>>"), "(raw (raw u8))");
    EXPECT_EQ(type_dump("raw<sqlite.sqlite3>"), "(raw sqlite.sqlite3)");
}

TEST(ParserTypes, ArrayTypes) {
    EXPECT_EQ(type_dump("u8[4]"), "(array u8 4)");
    EXPECT_EQ(type_dump("Vec<u8>[N + 1]"), "(array Vec<u8> (+ N 1))");
    EXPECT_EQ(type_dump("i32[2][3]"), "(array (array i32 2) 3)");
}

TEST(ParserTypes, ShiftRightClosesNestedGenerics) {
    EXPECT_EQ(type_dump("Vec<Vec<i32>>"), "Vec<Vec<i32>>");
    EXPECT_EQ(type_dump("Map<K, Vec<Vec<V>>>"), "Map<K,Vec<Vec<V>>>");
}

TEST(ParserTypes, GreaterEqualAfterGenericsIsSplit) {
    const Parsed parsed =
        parse_source("fn t() { let x: Vec<i32>= f(); let y: Vec<Vec<i32>>= g(); }");

    EXPECT_TRUE(parsed.ok());
    EXPECT_EQ(
        parsed.dump_all(),
        "(fn t () (block (let x Vec<i32> (call f)) (let y Vec<Vec<i32>> (call g))))\n"
    );
}

TEST(ParserTypes, MissingTypeIsReported) {
    EXPECT_EQ(type_dump("+"), "ERROR E-PARSE-TYPE");
}

TEST(ParserPatterns, SimplePatterns) {
    EXPECT_EQ(pattern_dump("_"), "_");
    EXPECT_EQ(pattern_dump("x"), "x");
    EXPECT_EQ(pattern_dump("mut x"), "(mut x)");
    EXPECT_EQ(pattern_dump("42"), "42");
    EXPECT_EQ(pattern_dump("-1"), "-1");
    EXPECT_EQ(pattern_dump("'c'"), "'c'");
}

TEST(ParserPatterns, PathPatterns) {
    EXPECT_EQ(pattern_dump("Shape.Unit"), "Shape.Unit");
    EXPECT_EQ(pattern_dump("a.b.C"), "a.b.C");
}

TEST(ParserPatterns, TupleVariantPatterns) {
    EXPECT_EQ(pattern_dump("Some(x)"), "(Some x)");
    EXPECT_EQ(pattern_dump("Shape.Circle(r, _)"), "(Shape.Circle r _)");
    EXPECT_EQ(pattern_dump("Ok(Some(v))"), "(Ok (Some v))");
    EXPECT_EQ(pattern_dump("None()"), "(None)");
}

TEST(ParserPatterns, StructVariantPatterns) {
    EXPECT_EQ(pattern_dump("Shape.Rect { w, h }"), "(struct Shape.Rect w h)");
    EXPECT_EQ(pattern_dump("Shape.Rect { w: width, h }"), "(struct Shape.Rect (w width) h)");
    EXPECT_EQ(pattern_dump("Shape.Rect { w, .. }"), "(struct Shape.Rect w ..)");
}

TEST(ParserPatterns, TuplePatternsDesugarToBuiltinStructPatterns) {
    EXPECT_EQ(pattern_dump("(a, b)"), "(struct (,) (0 a) (1 b))");
    EXPECT_EQ(pattern_dump("(a, (b, _))"), "(struct (,) (0 a) (1 (struct (,) (0 b) (1 _))))");
    EXPECT_EQ(pattern_dump("(Some(x), 1)"), "(struct (,) (0 (Some x)) (1 1))");
    EXPECT_EQ(pattern_dump("(a,)"), "ERROR E-PARSE-PATTERN");
}

TEST(ParserPatterns, OrPatterns) {
    EXPECT_EQ(pattern_dump("A | B.C | 3"), "(or A B.C 3)");
}

TEST(ParserPatterns, InvalidPatternIsReported) {
    EXPECT_EQ(pattern_dump("("), "ERROR E-PARSE-PATTERN");
}

TEST(ParserTypes, FunctionPointerTypes) {
    EXPECT_EQ(type_dump("fn()"), "(fnptr () -)");
    EXPECT_EQ(type_dump("fn(i32, &T) -> bool"), "(fnptr (i32 (& T)) bool)");
    EXPECT_EQ(type_dump("fn(fn(u8) -> u8) -> raw<u8>"), "(fnptr ((fnptr (u8) u8)) (raw u8))");
    EXPECT_EQ(type_dump("fn(i32,) -> i32"), "(fnptr (i32) i32)");
}

TEST(ParserTypes, CallableBoundTypes) {
    EXPECT_EQ(type_dump("Fn(i32) -> bool"), "(fnbound (i32) bool)");
    EXPECT_EQ(type_dump("Fn()"), "(fnbound () -)");
    EXPECT_EQ(type_dump("Fn"), "Fn");
    EXPECT_EQ(type_dump("FnOnce(i32) -> bool"), "(fnoncebound (i32) bool)");
    EXPECT_EQ(type_dump("FnOnce()"), "(fnoncebound () -)");
}

TEST(ParserTypes, FunctionPointerArrays) {
    EXPECT_EQ(type_dump("fn(i32) -> i32[4]"), "(fnptr (i32) (array i32 4))");
}

TEST(ParserTypes, ExplicitLifetimesAreReserved) {
    EXPECT_EQ(type_dump("&'a T"), "ERROR E-PARSE-LIFETIME-RESERVED");
    EXPECT_EQ(type_dump("&'a mut T"), "ERROR E-PARSE-LIFETIME-RESERVED");
    EXPECT_EQ(type_dump("&mut 'a T"), "ERROR E-PARSE-LIFETIME-RESERVED");
    EXPECT_EQ(type_dump("Ref<'a, T>"), "ERROR E-PARSE-LIFETIME-RESERVED");
}

TEST(ParserTypes, LifetimeDiagnosticIsTheOnlyErrorAndKeepsTheType) {
    const Parsed parsed = parse_source("fn f(x: &'a mut T) -> &'a T;");

    EXPECT_EQ(
        parsed.codes(),
        (std::vector<std::string>{"E-PARSE-LIFETIME-RESERVED", "E-PARSE-LIFETIME-RESERVED"})
    );
    EXPECT_EQ(parsed.dump_all(), "(fn f (x:(&mut T)) -> (& T))\n");
}

TEST(ParserTypes, LifetimeParametersAreReserved) {
    const Parsed parsed = parse_source("fn f<'a, T>(x: T);");

    EXPECT_EQ(parsed.codes(), std::vector<std::string>{"E-PARSE-LIFETIME-RESERVED"});
    EXPECT_EQ(parsed.dump_all(), "(fn f<T> (x:T))\n");
}
}
