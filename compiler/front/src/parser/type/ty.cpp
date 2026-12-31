#include "parser/parser.hpp"

#include <span>

#include "ast/tuple.hpp"

namespace mosaic::front {

TypeId Parser::parse_type() {
    const std::uint32_t start = start_offset();

    const NestingGuard guard(*this);
    if (!guard.ok()) {
        return error_type(start);
    }

    TypeId type = parse_type_atom();

    while (at(TokenKind::LeftBracket)) {
        advance();

        ExprId length;
        {
            const StructLiteralScope scope(*this, true);
            length = parse_expr();
        }
        expect(TokenKind::RightBracket);

        type = add_type(start, ArrayType{.element = type, .length = length});
    }

    return type;
}

TypeId Parser::parse_type_atom() {
    const std::uint32_t start = start_offset();

    if (at(TokenKind::Amp) || at(TokenKind::AmpAmp)) {
        eat_amp();
        reject_lifetime();
        const bool is_mut = eat(TokenKind::Mut);
        reject_lifetime();
        const TypeId inner = parse_type();
        return add_type(start, RefType{.inner = inner, .is_mut = is_mut});
    }

    if (at_identifier("raw") && kind_at(1) == TokenKind::Less) {
        advance();
        advance();
        const TypeId inner = parse_type();
        eat_closing_angle();
        return add_type(start, RawType{.inner = inner});
    }

    const bool fn_once = at_identifier("FnOnce");
    if (at(TokenKind::Fn) || fn_once ||
        (kind_at(1) == TokenKind::LeftParen && at_identifier("Fn"))) {
        return parse_fn_pointer_type();
    }

    if (at(TokenKind::LeftParen)) {
        return parse_tuple_type();
    }

    if (at(TokenKind::Identifier)) {
        return parse_path_type();
    }

    error_expected(parse_error::type, "type");
    return error_type(start);
}

TypeId Parser::parse_fn_pointer_type() {
    const std::uint32_t start = start_offset();
    const bool is_once = at_identifier("FnOnce");
    const bool is_bound = is_once || at(TokenKind::Identifier);
    advance();

    expect(TokenKind::LeftParen);
    Scratch<TypeId> params(buffers_.types);
    while (!at(TokenKind::RightParen) && !at(TokenKind::EndOfFile)) {
        params.push(parse_type());

        if (!eat(TokenKind::Comma)) {
            break;
        }
    }
    expect(TokenKind::RightParen);
    const List<TypeId> list = params.finish(ast_.type_lists);

    TypeId ret;
    if (eat(TokenKind::Arrow)) {
        ret = parse_type();
    }

    return add_type(
        start,
        FnPtrType{.params = list, .ret = ret, .is_bound = is_bound, .is_once = is_once}
    );
}

TypeId Parser::parse_tuple_type() {
    const std::uint32_t start = start_offset();
    advance();

    Scratch<TypeId> elements(buffers_.types);
    while (!at(TokenKind::RightParen) && !at(TokenKind::EndOfFile)) {
        elements.push(parse_type());

        if (!eat(TokenKind::Comma)) {
            break;
        }
    }
    expect(TokenKind::RightParen);

    const List<TypeId> list = elements.finish(ast_.type_lists);
    const std::size_t arity = list.count;
    if (arity < min_tuple_arity || arity > max_tuple_arity) {
        error(
            parse_error::type,
            span_from(start),
            "a tuple type needs between 2 and 8 element types"
        );
        return error_type(start);
    }

    const base::Symbol name = tuple_symbol(arity);
    const List<base::Symbol> segments = ast_.symbol_lists.add(std::span(&name, 1));
    return add_type(start, PathType{.segments = segments, .generics = list});
}

bool Parser::reject_lifetime() {
    if (!at(TokenKind::Label)) {
        return false;
    }

    error(
        parse_error::lifetime_reserved,
        peek().span(),
        "explicit lifetimes are reserved and not part of the language yet; lifetimes are inferred"
    );
    advance();
    return true;
}

TypeId Parser::parse_path_type() {
    const std::uint32_t start = start_offset();
    const List<base::Symbol> segments = parse_path();

    List<TypeId> generics;
    if (at(TokenKind::Less)) {
        generics = parse_generic_args();
    }

    return add_type(start, PathType{.segments = segments, .generics = generics});
}

bool Parser::starts_const_arg() const {
    const TokenKind first = kind_at();
    switch (first) {
    case TokenKind::Integer:
    case TokenKind::Float:
    case TokenKind::Char:
    case TokenKind::String:
    case TokenKind::CString:
    case TokenKind::True:
    case TokenKind::False:
    case TokenKind::Null:
    case TokenKind::Minus:
        return true;
    default:
        return false;
    }
}

List<TypeId> Parser::parse_generic_args() {
    expect(TokenKind::Less);

    Scratch<TypeId> args(buffers_.types);
    while (!at(TokenKind::Greater) && !at(TokenKind::EndOfFile)) {
        if (reject_lifetime()) {
            if (!eat(TokenKind::Comma)) {
                break;
            }
            continue;
        }

        if (starts_const_arg()) {
            const std::uint32_t start = start_offset();
            const bool previous = stop_at_greater_;
            stop_at_greater_ = true;
            const ExprId value = parse_expr();
            stop_at_greater_ = previous;
            args.push(add_type(start, ConstType{.value = value}));
        } else {
            args.push(parse_type());
        }

        if (!eat(TokenKind::Comma)) {
            break;
        }
    }

    eat_closing_angle();
    return args.finish(ast_.type_lists);
}

List<TypeId> Parser::parse_bounds() {
    Scratch<TypeId> bounds(buffers_.types);
    bounds.push(parse_type());

    while (eat(TokenKind::Plus)) {
        bounds.push(parse_type());
    }

    return bounds.finish(ast_.type_lists);
}

}
