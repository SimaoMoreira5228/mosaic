#include "parser/parser.hpp"

#include <span>

#include "ast/tuple.hpp"

namespace mosaic::front {

PatternId Parser::parse_pattern() {
    const std::uint32_t start = start_offset();

    const NestingGuard guard(*this);
    if (!guard.ok()) {
        return error_pattern(start);
    }

    const PatternId first = parse_pattern_atom();
    if (!at(TokenKind::Pipe)) {
        return first;
    }

    Scratch<PatternId> alternatives(buffers_.patterns);
    alternatives.push(first);
    while (eat(TokenKind::Pipe)) {
        alternatives.push(parse_pattern_atom());
    }

    const List<PatternId> list = alternatives.finish(ast_.pattern_lists);
    return add_pattern(start, OrPattern{.alternatives = list});
}

PatternId Parser::parse_pattern_atom() {
    const std::uint32_t start = start_offset();

    switch (kind_at()) {
    case TokenKind::Identifier:
        if (at_identifier("_")) {
            advance();
            return add_pattern(start, WildcardPattern{});
        }
        return parse_path_pattern();
    case TokenKind::Mut:
        return parse_binding_pattern();
    case TokenKind::Amp:
        return parse_reference_pattern();
    case TokenKind::LeftParen:
        return parse_tuple_pattern();
    case TokenKind::Minus:
    case TokenKind::Integer:
    case TokenKind::Float:
    case TokenKind::String:
    case TokenKind::CString:
    case TokenKind::Char:
    case TokenKind::True:
    case TokenKind::False:
    case TokenKind::Null:
        return parse_literal_pattern();
    default:
        error_expected(parse_error::pattern, "pattern");
        return error_pattern(start);
    }
}

PatternId Parser::parse_binding_pattern() {
    const std::uint32_t start = start_offset();
    advance();

    const std::uint32_t name_start = start_offset();
    const base::Symbol name = expect_identifier();
    return add_pattern(
        start,
        BindingPattern{.name = name, .is_mut = true, .name_span = span_from(name_start)}
    );
}

PatternId Parser::parse_reference_pattern() {
    const std::uint32_t start = start_offset();
    advance();

    const bool is_mut = eat(TokenKind::Mut);
    if (!at(TokenKind::Identifier)) {
        error_expected(parse_error::pattern, "a binding name");
        return error_pattern(start);
    }

    const std::uint32_t name_start = start_offset();
    const base::Symbol name = expect_identifier();
    return add_pattern(
        start,
        BindingPattern{
            .name = name,
            .is_mut = false,
            .mode = is_mut ? BindingMode::RefMut : BindingMode::Ref,
            .name_span = span_from(name_start),
        }
    );
}

PatternId Parser::parse_literal_pattern() {
    const std::uint32_t start = start_offset();
    const bool negated = eat(TokenKind::Minus);

    if (negated && !at(TokenKind::Integer) && !at(TokenKind::Float)) {
        error_expected(parse_error::pattern, "numeric literal");
        return error_pattern(start);
    }

    const Literal literal = parse_literal();
    return add_pattern(start, LiteralPattern{.literal = literal, .negated = negated});
}

PatternId Parser::parse_path_pattern() {
    const std::uint32_t start = start_offset();
    const List<base::Symbol> segments = parse_path();

    if (at(TokenKind::LeftParen)) {
        const List<PatternId> elements = parse_pattern_elements();
        return add_pattern(start, VariantPattern{.segments = segments, .elements = elements});
    }

    if (at(TokenKind::LeftBrace)) {
        bool has_rest = false;
        const List<FieldPattern> fields = parse_field_patterns(has_rest);
        return add_pattern(
            start,
            StructPattern{.segments = segments, .fields = fields, .has_rest = has_rest}
        );
    }

    if (segments.count == 1) {
        const base::Symbol name = ast_.symbol_lists[segments][0];
        return add_pattern(
            start,
            BindingPattern{.name = name, .is_mut = false, .name_span = span_from(start)}
        );
    }

    return add_pattern(start, PathPattern{.segments = segments});
}

PatternId Parser::parse_tuple_pattern() {
    const std::uint32_t start = start_offset();
    const List<PatternId> elements = parse_pattern_elements();
    const std::size_t arity = elements.count;
    if (arity < min_tuple_arity || arity > max_tuple_arity) {
        error(
            parse_error::pattern,
            span_from(start),
            "a tuple pattern needs between 2 and 8 elements"
        );
        return error_pattern(start);
    }

    const base::Symbol name = tuple_symbol(arity);
    const List<base::Symbol> segments = ast_.symbol_lists.add(std::span(&name, 1));

    Scratch<FieldPattern> fields(buffers_.field_patterns);
    for (std::size_t index = 0; index < arity; ++index) {
        const PatternId element = ast_.pattern_lists[elements][index];
        fields.push(
            FieldPattern{
                .span = ast_.patterns[element].span,
                .name = interner_.intern(tuple_field_name(index)),
                .pattern = element,
                .name_span = ast_.patterns[element].span,
            }
        );
    }

    const List<FieldPattern> list = fields.finish(ast_.field_patterns);
    return add_pattern(start, StructPattern{.segments = segments, .fields = list});
}

List<PatternId> Parser::parse_pattern_elements() {
    expect(TokenKind::LeftParen);

    Scratch<PatternId> elements(buffers_.patterns);
    while (!at(TokenKind::RightParen) && !at(TokenKind::EndOfFile)) {
        elements.push(parse_pattern());

        if (!eat(TokenKind::Comma)) {
            break;
        }
    }

    expect(TokenKind::RightParen);
    return elements.finish(ast_.pattern_lists);
}

List<FieldPattern> Parser::parse_field_patterns(bool& has_rest) {
    expect(TokenKind::LeftBrace);

    Scratch<FieldPattern> fields(buffers_.field_patterns);
    while (!at(TokenKind::RightBrace) && !at(TokenKind::EndOfFile)) {
        if (eat(TokenKind::DotDot)) {
            has_rest = true;
            break;
        }

        const std::uint32_t start = start_offset();
        const std::uint32_t name_start = start_offset();
        const base::Symbol name = expect_identifier();
        const base::Span name_span = span_from(name_start);

        PatternId pattern;
        if (eat(TokenKind::Colon)) {
            pattern = parse_pattern();
        }

        fields.push(
            FieldPattern{
                .span = span_from(start),
                .name = name,
                .pattern = pattern,
                .name_span = name_span,
            }
        );

        if (!eat(TokenKind::Comma)) {
            break;
        }
    }

    expect(TokenKind::RightBrace);
    return fields.finish(ast_.field_patterns);
}

}
