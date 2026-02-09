#include <gtest/gtest.h>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "literal/number.hpp"
#include "literal/text.hpp"
#include "parse_fixture.hpp"

namespace mosaic::front {

namespace {

std::string decoded_string(std::string_view text) {
    std::string out;
    decode_string(text, out);
    return out;
}

Literal first_literal(const Parsed& parsed) {
    const BlockExpr& body = parsed.first_body();
    return std::get<LiteralExpr>(parsed.ast.exprs[body.tail].data).literal;
}

Parsed parse_literal_expr(std::string_view expr) {
    return parse_source("fn t() { " + std::string(expr) + " }");
}

}

TEST(LiteralNumbers, DecimalWithUnderscores) {
    const DecodedInteger decoded = decode_integer("1_000_000");

    EXPECT_EQ(decoded.value, 1000000U);
    EXPECT_EQ(decoded.suffix, LiteralSuffix::None);
    EXPECT_EQ(decoded.error, NumberError::None);
}

TEST(LiteralNumbers, RadixPrefixes) {
    EXPECT_EQ(decode_integer("0xFF").value, 255U);
    EXPECT_EQ(decode_integer("0xdead_beef").value, 0xDEADBEEFU);
    EXPECT_EQ(decode_integer("0b1010").value, 10U);
    EXPECT_EQ(decode_integer("0o777").value, 511U);
    EXPECT_EQ(decode_integer("0").value, 0U);
}

TEST(LiteralNumbers, IntegerSuffixes) {
    EXPECT_EQ(decode_integer("5u8").suffix, LiteralSuffix::U8);
    EXPECT_EQ(decode_integer("5i64").suffix, LiteralSuffix::I64);
    EXPECT_EQ(decode_integer("5usize").suffix, LiteralSuffix::Usize);
    EXPECT_EQ(decode_integer("5isize").suffix, LiteralSuffix::Isize);
    EXPECT_EQ(decode_integer("0xFFu16").value, 255U);
    EXPECT_EQ(decode_integer("0xFFu16").suffix, LiteralSuffix::U16);
    EXPECT_EQ(decode_integer("0b11_i8").suffix, LiteralSuffix::I8);
}

TEST(LiteralNumbers, U64BoundaryAndOverflow) {
    const DecodedInteger max = decode_integer("18446744073709551615");
    EXPECT_EQ(max.value, UINT64_MAX);
    EXPECT_EQ(max.error, NumberError::None);

    const DecodedInteger over = decode_integer("18446744073709551616");
    EXPECT_EQ(over.error, NumberError::Overflow);

    EXPECT_EQ(decode_integer("0xFFFFFFFFFFFFFFFF").error, NumberError::None);
    EXPECT_EQ(decode_integer("0x1FFFFFFFFFFFFFFFF").error, NumberError::Overflow);
    EXPECT_EQ(decode_integer("0x1_0000_0000_0000_0000u8").error, NumberError::Overflow);
}

TEST(LiteralNumbers, MalformedIntegersNeverCrash) {
    EXPECT_EQ(decode_integer("").value, 0U);
    EXPECT_EQ(decode_integer("0x").value, 0U);
    EXPECT_EQ(decode_integer("0b12").value, 1U);
    EXPECT_EQ(decode_integer("_").value, 0U);
}

TEST(LiteralNumbers, Floats) {
    EXPECT_DOUBLE_EQ(decode_float("3.14159").value, 3.14159);
    EXPECT_DOUBLE_EQ(decode_float("1e3").value, 1000.0);
    EXPECT_DOUBLE_EQ(decode_float("2.5E-2").value, 0.025);
    EXPECT_DOUBLE_EQ(decode_float("1_0.5_0").value, 10.5);
    EXPECT_EQ(decode_float("1.5f64").suffix, LiteralSuffix::F64);
    EXPECT_EQ(decode_float("1f32").suffix, LiteralSuffix::F32);
    EXPECT_DOUBLE_EQ(decode_float("1f32").value, 1.0);
}

TEST(LiteralNumbers, FloatSuffixRoundsToSinglePrecision) {
    EXPECT_EQ(decode_float("0.1f32").value, static_cast<double>(0.1F));
    EXPECT_NE(decode_float("0.1f64").value, static_cast<double>(0.1F));
}

TEST(LiteralNumbers, FloatRange) {
    EXPECT_EQ(decode_float("1e999").error, NumberError::OutOfRange);
    EXPECT_EQ(decode_float("1e50f32").error, NumberError::OutOfRange);
    EXPECT_EQ(decode_float("1e50f64").error, NumberError::None);
    EXPECT_EQ(decode_float("1e308").error, NumberError::None);
}

TEST(LiteralNumbers, LongFloatsFallBackToHeap) {
    const DecodedFloat fits = decode_float(std::string(300, '1') + ".5");
    EXPECT_EQ(fits.error, NumberError::None);
    EXPECT_GT(fits.value, 1e298);

    const DecodedFloat huge = decode_float(std::string(400, '1') + ".5");
    EXPECT_EQ(huge.error, NumberError::OutOfRange);
}

TEST(LiteralText, CStringLiterals) {
    const Parsed parsed = parse_literal_expr(R"(c"a\tb")");
    const Literal literal = first_literal(parsed);

    EXPECT_EQ(literal.kind, LiteralKind::CString);
    EXPECT_EQ(parsed.ast.strings[literal.bytes()], "a\tb");
}

TEST(LiteralText, PlainStringsAreCopied) {
    EXPECT_EQ(decoded_string("\"hello\""), "hello");
    EXPECT_EQ(decoded_string("\"\""), "");
    EXPECT_EQ(decoded_string("\"h\xC3\xA9llo\""), "h\xC3\xA9llo");
}

TEST(LiteralText, SimpleEscapes) {
    EXPECT_EQ(decoded_string(R"("a\nb\rc\td")"), "a\nb\rc\td");
    EXPECT_EQ(decoded_string(R"("\\ \" \'")"), "\\ \" '");
    EXPECT_EQ(decoded_string(R"("\0")"), std::string(1, '\0'));
}

TEST(LiteralText, HexEscapes) {
    EXPECT_EQ(decoded_string(R"("\x41\x7f")"), "A\x7F");
}

TEST(LiteralText, UnicodeEscapesEncodeToUtf8) {
    EXPECT_EQ(decoded_string(R"("\u{41}")"), "A");
    EXPECT_EQ(decoded_string(R"("\101\a")"), "A\a");
    EXPECT_EQ(decoded_string(R"("\u{e9}")"), "\xC3\xA9");
    EXPECT_EQ(decoded_string(R"("\u{20AC}")"), "\xE2\x82\xAC");
    EXPECT_EQ(decoded_string(R"("\u{1F600}")"), "\xF0\x9F\x98\x80");
    EXPECT_EQ(decoded_string(R"("\u{10FFFF}")"), "\xF4\x8F\xBF\xBF");
}

TEST(LiteralText, InvalidEscapesBecomeReplacementCharacter) {
    const std::string replacement = "\xEF\xBF\xBD";

    EXPECT_EQ(decoded_string(R"("\q")"), replacement);
    EXPECT_EQ(decoded_string(R"("\xFF")"), replacement);
    EXPECT_EQ(decoded_string(R"("\xZ1")"), replacement);
    EXPECT_EQ(decoded_string(R"("\u{D800}")"), replacement);
    EXPECT_EQ(decoded_string(R"("\u{110000}")"), replacement);
    EXPECT_EQ(decoded_string(R"("\u{}")"), replacement);
    EXPECT_EQ(decoded_string(R"("\u{1234567}")"), replacement);
}

TEST(LiteralText, TruncatedInputNeverReadsOutOfBounds) {
    decoded_string("\"abc\\");
    decoded_string("\"\\x4");
    decoded_string("\"\\u{12");
    decoded_string("\"\\u");
    decoded_string("\"");
    decoded_string("");
    decoded_string("\"\xC3");
    decoded_string("\"\xFF\xFF\"");
    SUCCEED();
}

TEST(LiteralText, CharLiterals) {
    EXPECT_EQ(decode_char("'a'"), U'a');
    EXPECT_EQ(decode_char("'\\n'"), U'\n');
    EXPECT_EQ(decode_char("'\\''"), U'\'');
    EXPECT_EQ(decode_char("'\\u{1F600}'"), 0x1F600U);
    EXPECT_EQ(decode_char("'\xC3\xA9'"), 0xE9U);
    EXPECT_EQ(decode_char("'\xE2\x82\xAC'"), 0x20ACU);
    EXPECT_EQ(decode_char("'\\x41'"), U'A');
}

TEST(LiteralText, MalformedCharsAreReplacement) {
    EXPECT_EQ(decode_char("''"), replacement_scalar);
    EXPECT_EQ(decode_char("'"), replacement_scalar);
    EXPECT_EQ(decode_char(""), replacement_scalar);
    EXPECT_EQ(decode_char("'\\"), replacement_scalar);
    EXPECT_EQ(decode_char("'\xC3"), replacement_scalar);
}

TEST(LiteralParse, IntegerValueAndSuffixAreStored) {
    const Parsed parsed = parse_literal_expr("0xFFu8");
    ASSERT_TRUE(parsed.ok());

    const Literal literal = first_literal(parsed);
    EXPECT_EQ(literal.kind, LiteralKind::Integer);
    EXPECT_EQ(literal.integer(), 255U);
    EXPECT_EQ(literal.suffix, LiteralSuffix::U8);
}

TEST(LiteralParse, FloatValueIsStored) {
    const Parsed parsed = parse_literal_expr("2.5e1f64");
    ASSERT_TRUE(parsed.ok());

    const Literal literal = first_literal(parsed);
    EXPECT_EQ(literal.kind, LiteralKind::Float);
    EXPECT_DOUBLE_EQ(literal.real(), 25.0);
    EXPECT_EQ(literal.suffix, LiteralSuffix::F64);
}

TEST(LiteralParse, StringBytesLiveInTheSharedPool) {
    const Parsed parsed = parse_source("fn t() { f(\"ab\\n\", \"\\u{e9}\"); }");
    ASSERT_TRUE(parsed.ok());

    const StmtId stmt = parsed.ast.stmt_lists[parsed.first_body().statements][0];
    const auto& call = std::get<CallExpr>(
        parsed.ast.exprs[std::get<ExprStmt>(parsed.ast.stmts[stmt].data).expr].data
    );
    const auto args = parsed.ast.expr_lists[call.args];

    const Literal first = std::get<LiteralExpr>(parsed.ast.exprs[args[0]].data).literal;
    const Literal second = std::get<LiteralExpr>(parsed.ast.exprs[args[1]].data).literal;

    EXPECT_EQ(parsed.ast.strings[first.bytes()], "ab\n");
    EXPECT_EQ(parsed.ast.strings[second.bytes()], "\xC3\xA9");
    EXPECT_EQ(parsed.ast.strings.size(), 5U);
}

TEST(LiteralParse, CharScalarIsStored) {
    const Parsed parsed = parse_literal_expr("'\\u{1F600}'");
    ASSERT_TRUE(parsed.ok());

    EXPECT_EQ(first_literal(parsed).scalar(), 0x1F600U);
}

TEST(LiteralParse, PatternLiteralsAreDecoded) {
    const Parsed parsed = parse_source("fn t() { let 0x10 = x; }");
    ASSERT_TRUE(parsed.ok());

    const StmtId stmt = parsed.ast.stmt_lists[parsed.first_body().statements][0];
    const auto& let = std::get<LetStmt>(parsed.ast.stmts[stmt].data);
    const auto& pattern = std::get<LiteralPattern>(parsed.ast.patterns[let.pattern].data);

    EXPECT_EQ(pattern.literal.integer(), 16U);
}

TEST(LiteralParse, IntegerOverflowIsReported) {
    const Parsed parsed = parse_literal_expr("18446744073709551616");

    EXPECT_EQ(parsed.codes(), std::vector<std::string>{"E-PARSE-INT-OVERFLOW"});
}

TEST(LiteralParse, MaxU64IsAccepted) {
    const Parsed parsed = parse_literal_expr("18446744073709551615");

    ASSERT_TRUE(parsed.ok());
    EXPECT_EQ(first_literal(parsed).integer(), UINT64_MAX);
}

TEST(LiteralParse, FloatOutOfRangeIsReported) {
    EXPECT_EQ(parse_literal_expr("1e999").codes(), std::vector<std::string>{"E-PARSE-FLOAT-RANGE"});
    EXPECT_EQ(
        parse_literal_expr("1e50f32").codes(),
        std::vector<std::string>{"E-PARSE-FLOAT-RANGE"}
    );
}

TEST(LiteralParse, IntegerSuffixOnFloatIsReported) {
    EXPECT_EQ(
        parse_literal_expr("1.5u8").codes(),
        std::vector<std::string>{"E-PARSE-FLOAT-SUFFIX"}
    );
}

TEST(LiteralParse, BadEscapesAreReportedOnceByTheLexer) {
    const Parsed parsed = parse_literal_expr("\"\\q\"");

    EXPECT_EQ(parsed.codes(), std::vector<std::string>{"E-LEX-ESCAPE"});
    EXPECT_EQ(parsed.ast.strings.size(), 3U);
}

TEST(LiteralParse, UnterminatedStringDoesNotCrash) {
    const Parsed parsed = parse_source("fn t() { \"abc\\");

    EXPECT_FALSE(parsed.ok());
}

}
