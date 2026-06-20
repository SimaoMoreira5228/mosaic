#include <bit>

#include "literal/number.hpp"
#include "literal/text.hpp"
#include "parser/parser.hpp"

namespace mosaic::front {

std::optional<LiteralKind> literal_kind(TokenKind kind) {
    switch (kind) {
    case TokenKind::Integer:
        return LiteralKind::Integer;
    case TokenKind::Float:
        return LiteralKind::Float;
    case TokenKind::String:
        return LiteralKind::String;
    case TokenKind::CString:
        return LiteralKind::CString;
    case TokenKind::Char:
        return LiteralKind::Char;
    case TokenKind::True:
        return LiteralKind::True;
    case TokenKind::False:
        return LiteralKind::False;
    case TokenKind::Null:
        return LiteralKind::Null;
    default:
        return std::nullopt;
    }
}

Literal Parser::parse_literal() {
    const std::optional<LiteralKind> kind = literal_kind(kind_at());
    if (!kind) {
        error_expected(parse_error::expression, "literal");
        return Literal{.kind = LiteralKind::Null, .text = error_symbol_};
    }

    const Token token = peek();
    Literal literal{.kind = *kind, .text = symbol_of(token)};

    switch (*kind) {
    case LiteralKind::Integer:
        decode_integer_literal(token, literal);
        break;
    case LiteralKind::Float:
        decode_float_literal(token, literal);
        break;
    case LiteralKind::String:
        decode_string_literal(token, literal);
        break;
    case LiteralKind::CString:
        decode_c_string_literal(token, literal);
        break;
    case LiteralKind::Char:
        literal.set_bits(decode_char(text_of(token)));
        break;
    case LiteralKind::True:
    case LiteralKind::False:
    case LiteralKind::Null:
        break;
    }

    advance();
    return literal;
}

void Parser::decode_integer_literal(const Token& token, Literal& literal) {
    const DecodedInteger decoded = decode_integer(text_of(token));
    literal.set_bits(decoded.value);
    literal.suffix = decoded.suffix;

    if (decoded.error == NumberError::Overflow) {
        error(
            parse_error::integer_overflow,
            token.span(),
            "integer literal does not fit in 64 bits"
        );
    }
}

void Parser::decode_float_literal(const Token& token, Literal& literal) {
    const DecodedFloat decoded = decode_float(text_of(token));
    literal.set_bits(std::bit_cast<std::uint64_t>(decoded.value));
    literal.suffix = decoded.suffix;

    if (decoded.error == NumberError::OutOfRange) {
        error(parse_error::float_range, token.span(), "floating-point literal is out of range");
        return;
    }

    if (decoded.suffix != LiteralSuffix::None && !is_float_suffix(decoded.suffix)) {
        error(
            parse_error::float_suffix,
            token.span(),
            "integer suffix on a floating-point literal"
        );
    }
}

void Parser::decode_string_literal(const Token& token, Literal& literal) {
    const std::size_t mark = ast_.strings.size();
    decode_string(text_of(token), ast_.strings.buffer());
    const ByteRange range = ast_.strings.since(mark);
    literal.low = range.start;
    literal.high = range.count;
}

void Parser::decode_c_string_literal(const Token& token, Literal& literal) {
    std::string_view text = text_of(token);
    if (text.starts_with('c')) {
        text.remove_prefix(1);
    }

    const std::size_t mark = ast_.strings.size();
    decode_string(text, ast_.strings.buffer());
    const ByteRange range = ast_.strings.since(mark);
    literal.low = range.start;
    literal.high = range.count;
}

}
