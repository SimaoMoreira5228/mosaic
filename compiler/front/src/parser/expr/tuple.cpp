#include <span>

#include "ast/tuple.hpp"
#include "parser/parser.hpp"

namespace mosaic::front {

base::Symbol Parser::tuple_symbol(std::size_t arity) {
    return interner_.intern(tuple_type_name(arity));
}

ExprId Parser::parse_tuple_rest(ExprId first, std::uint32_t start) {
    Scratch<ExprId> elements(buffers_.exprs);
    elements.push(first);

    while (eat(TokenKind::Comma)) {
        if (at(TokenKind::RightParen)) {
            break;
        }
        elements.push(parse_expr());
    }
    expect(TokenKind::RightParen);

    const List<ExprId> list = elements.finish(ast_.expr_lists);
    const std::size_t arity = list.count;
    if (arity < min_tuple_arity || arity > max_tuple_arity) {
        error(parse_error::expression, span_from(start), "a tuple needs between 2 and 8 elements");
        return error_expr(start);
    }

    const base::Symbol name = tuple_symbol(arity);
    const ExprId path = add_expr(start, NameExpr{.name = name, .generics = {}});

    Scratch<FieldInit> fields(buffers_.field_inits);
    for (std::size_t index = 0; index < arity; ++index) {
        const ExprId element = ast_.expr_lists[list][index];
        fields.push(
            FieldInit{
                .span = ast_.exprs[element].span,
                .name = interner_.intern(tuple_field_name(index)),
                .value = element,
                .name_span = ast_.exprs[element].span,
            }
        );
    }

    const List<FieldInit> inits = fields.finish(ast_.field_inits);
    return add_expr(start, StructLiteralExpr{.path = path, .fields = inits});
}

ExprId Parser::parse_tuple_field(ExprId receiver, std::uint32_t start) {
    advance();
    const std::uint32_t name_offset = peek().start;
    const base::Symbol name = symbol_of(advance());

    return add_expr(start, FieldExpr{.base = receiver, .name = name, .name_offset = name_offset});
}

}
