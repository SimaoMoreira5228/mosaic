#include "parser/parser.hpp"

namespace mosaic::front {

ItemData Parser::parse_fn() {
    FnItem item;

    for (;;) {
        if (eat(TokenKind::Static)) {
            item.is_static = true;
        } else if (eat(TokenKind::Unsafe)) {
            item.is_unsafe = true;
        } else if (eat(TokenKind::Const)) {
            item.is_const = true;
        } else {
            break;
        }
    }

    expect(TokenKind::Fn);
    const std::uint32_t name_start = start_offset();
    item.name = expect_identifier();
    item.name_span = span_from(name_start);
    item.generics = parse_generic_params();

    expect(TokenKind::LeftParen);
    item.params = parse_params(item.receiver);
    expect(TokenKind::RightParen);

    if (eat(TokenKind::Arrow)) {
        item.ret = parse_type();
    }

    if (at(TokenKind::LeftBrace)) {
        item.body = parse_block();
    } else {
        expect(TokenKind::Semicolon);
    }

    return item;
}

List<GenericParam> Parser::parse_generic_params() {
    if (!eat(TokenKind::Less)) {
        return List<GenericParam>{};
    }

    Scratch<GenericParam> params(buffers_.generics);
    while (!at(TokenKind::Greater) && !at(TokenKind::EndOfFile)) {
        if (reject_lifetime()) {
            if (!eat(TokenKind::Comma)) {
                break;
            }
            continue;
        }

        const std::uint32_t start = start_offset();
        bool is_const = false;
        TypeId const_type;
        base::Symbol name;
        base::Span name_span;
        List<TypeId> bounds;

        if (eat(TokenKind::Const)) {
            is_const = true;
            const std::uint32_t name_start = start_offset();
            name = expect_identifier();
            name_span = span_from(name_start);
            expect(TokenKind::Colon);
            const_type = parse_type();
        } else {
            const std::uint32_t name_start = start_offset();
            name = expect_identifier();
            name_span = span_from(name_start);
            if (eat(TokenKind::Colon)) {
                bounds = parse_bounds();
            }
        }

        params.push(
            GenericParam{
                .span = span_from(start),
                .name = name,
                .bounds = bounds,
                .name_span = name_span,
                .is_const = is_const,
                .type = const_type,
            }
        );

        if (!eat(TokenKind::Comma)) {
            break;
        }
    }

    eat_closing_angle();
    return params.finish(ast_.generic_params);
}

List<Param> Parser::parse_params(Receiver& receiver) {
    Scratch<Param> params(buffers_.params);
    bool first = true;

    while (!at(TokenKind::RightParen) && !at(TokenKind::EndOfFile)) {
        const std::uint32_t start = start_offset();

        Receiver parsed = Receiver::None;
        if (parse_receiver(parsed)) {
            if (first) {
                receiver = parsed;
            } else {
                error(
                    parse_error::receiver,
                    span_from(start),
                    "a receiver must be the first parameter"
                );
            }
        } else {
            const std::uint32_t name_start = start_offset();
            const base::Symbol name = expect_identifier();
            const base::Span name_span = span_from(name_start);
            expect(TokenKind::Colon);
            const TypeId type = parse_type();
            ExprId default_value;
            if (eat(TokenKind::Equal)) {
                default_value = parse_expr();
            }
            params.push(
                Param{
                    .span = span_from(start),
                    .name = name,
                    .type = type,
                    .default_value = default_value,
                    .name_span = name_span,
                }
            );
        }

        first = false;
        if (!eat(TokenKind::Comma)) {
            break;
        }
    }

    return params.finish(ast_.params);
}

bool Parser::parse_receiver(Receiver& receiver) {
    if (eat(TokenKind::SelfValue)) {
        receiver = Receiver::Value;
        return true;
    }

    const bool is_ref = at(TokenKind::Amp);
    if (is_ref && kind_at(1) == TokenKind::SelfValue) {
        advance();
        advance();
        receiver = Receiver::Ref;
        return true;
    }

    if (is_ref && kind_at(1) == TokenKind::Mut && kind_at(2) == TokenKind::SelfValue) {
        advance();
        advance();
        advance();
        receiver = Receiver::RefMut;
        return true;
    }

    return false;
}

}
