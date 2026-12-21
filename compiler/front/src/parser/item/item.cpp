#include "literal/text.hpp"
#include "parser/parser.hpp"

namespace mosaic::front {

ItemId Parser::parse_item() {
    const ItemHeader header = parse_item_header();

    if (at_identifier("extern") && kind_at(1) == TokenKind::String) {
        advance();

        std::string language;
        decode_string(text_of(peek()), language);
        if (language != "C") {
            error_expected(parse_error::item, "`\"C\"` after `extern`");
        }
        advance();

        if (!at_fn_start()) {
            error_expected(parse_error::item, "`fn` after `extern \"C\"`");
            skip_item();
            return add_item(header, ErrorItem{});
        }

        ItemData data = parse_fn();
        auto& function = std::get<FnItem>(data);
        function.is_extern_c = true;
        if (function.body.valid()) {
            error_expected(parse_error::item, "an extern function without a body");
            function.body = {};
        }
        return add_item(header, data);
    }

    switch (kind_at()) {
    case TokenKind::Fn:
    case TokenKind::Static:
    case TokenKind::Unsafe:
        return add_item(header, parse_fn());
    case TokenKind::Const:
        if (at_fn_start()) {
            return add_item(header, parse_fn());
        }
        return add_item(header, parse_const());
    case TokenKind::Struct:
        return add_item(header, parse_struct());
    case TokenKind::Attribute:
        return add_item(header, parse_attribute());
    case TokenKind::Generator:
        return add_item(header, parse_generator());
    case TokenKind::Enum:
        return add_item(header, parse_enum());
    case TokenKind::Interface:
        return add_item(header, parse_interface());
    case TokenKind::Extend:
        return add_item(header, parse_extend());
    case TokenKind::Type:
        return add_item(header, parse_type_alias(false));
    case TokenKind::Distinct:
        advance();
        return add_item(header, parse_type_alias(true));
    case TokenKind::Test:
        return add_item(header, parse_test());
    default:
        error_expected(parse_error::item, "item");
        skip_item();
        return add_item(header, ErrorItem{});
    }
}

Parser::ItemHeader Parser::parse_item_header() {
    ItemHeader header;
    header.start = start_offset();
    header.attrs = parse_attrs();
    header.is_pub = eat(TokenKind::Pub);
    return header;
}

ItemId Parser::add_item(const ItemHeader& header, ItemData data) {
    return ast_.items.add(
        Item{
            .span = span_from(header.start),
            .attrs = header.attrs,
            .is_pub = header.is_pub,
            .data = data,
        }
    );
}

List<Attr> Parser::parse_attrs() {
    Scratch<Attr> attrs(buffers_.attrs);

    while (at(TokenKind::At)) {
        const std::uint32_t start = start_offset();
        advance();

        base::Symbol name = expect_identifier();
        Scratch<base::Symbol> path(buffers_.symbols);
        path.push(name);
        while (at(TokenKind::Dot) && kind_at(1) == TokenKind::Identifier) {
            advance();
            name = symbol_of(advance());
            path.push(name);
        }
        const List<base::Symbol> segments = path.finish(ast_.symbol_lists);

        const bool has_args = at(TokenKind::LeftParen);
        List<ExprId> args;
        if (has_args) {
            args = parse_call_args();
        }

        attrs.push(
            Attr{
                .span = span_from(start),
                .name = name,
                .path = segments,
                .args = args,
                .has_args = has_args,
            }
        );
    }

    return attrs.finish(ast_.attrs);
}

bool Parser::at_fn_start() const {
    switch (kind_at()) {
    case TokenKind::Fn:
    case TokenKind::Static:
    case TokenKind::Unsafe:
        return true;
    case TokenKind::Const: {
        const TokenKind next = kind_at(1);
        return next == TokenKind::Fn || next == TokenKind::Unsafe || next == TokenKind::Static;
    }
    default:
        return false;
    }
}

bool Parser::at_field_start() const {
    return at(TokenKind::Identifier) && kind_at(1) == TokenKind::Colon;
}

Field Parser::parse_field(const ItemHeader& header) {
    const std::uint32_t name_start = start_offset();
    const base::Symbol name = expect_identifier();
    const base::Span name_span = span_from(name_start);
    expect(TokenKind::Colon);
    const TypeId type = parse_type();
    expect(TokenKind::Semicolon);

    return Field{
        .span = span_from(header.start),
        .name = name,
        .type = type,
        .is_pub = header.is_pub,
        .name_span = name_span,
        .attrs = header.attrs,
    };
}

List<TypeId> Parser::parse_conformance() {
    if (!eat(TokenKind::Colon)) {
        return List<TypeId>{};
    }

    Scratch<TypeId> types(buffers_.types);
    do {
        types.push(parse_type());
    } while (eat(TokenKind::Comma));

    return types.finish(ast_.type_lists);
}

List<ItemId> Parser::parse_method_list() {
    Scratch<ItemId> methods(buffers_.items);

    while (!at(TokenKind::RightBrace) && !at(TokenKind::EndOfFile)) {
        const std::size_t before = pos_;
        const ItemHeader header = parse_item_header();

        if (at_fn_start()) {
            methods.push(add_item(header, parse_fn()));
        } else {
            error_expected(parse_error::item, "method");
            skip_member();
        }

        if (pos_ == before) {
            advance();
        }
    }

    return methods.finish(ast_.item_lists);
}

ItemData Parser::parse_struct() {
    advance();

    StructItem item;
    const std::uint32_t name_start = start_offset();
    item.name = expect_identifier();
    item.name_span = span_from(name_start);
    item.generics = parse_generic_params();
    item.conforms = parse_conformance();
    expect(TokenKind::LeftBrace);

    Scratch<Field> fields(buffers_.fields);
    Scratch<ItemId> methods(buffers_.items);

    while (!at(TokenKind::RightBrace) && !at(TokenKind::EndOfFile)) {
        const std::size_t before = pos_;
        const ItemHeader header = parse_item_header();

        if (at_fn_start()) {
            methods.push(add_item(header, parse_fn()));
        } else if (at_field_start()) {
            fields.push(parse_field(header));
        } else {
            error_expected(parse_error::item, "field or method");
            skip_member();
        }

        if (pos_ == before) {
            advance();
        }
    }

    expect(TokenKind::RightBrace);
    item.fields = fields.finish(ast_.fields);
    item.methods = methods.finish(ast_.item_lists);
    return item;
}

ItemData Parser::parse_attribute() {
    advance();

    StructItem item;
    const std::uint32_t name_start = start_offset();
    item.name = expect_identifier();
    item.name_span = span_from(name_start);
    item.generics = parse_generic_params();
    item.is_attribute = true;
    expect(TokenKind::LeftBrace);

    Scratch<Field> fields(buffers_.fields);
    while (!at(TokenKind::RightBrace) && !at(TokenKind::EndOfFile)) {
        const std::size_t before = pos_;
        const ItemHeader header = parse_item_header();
        if (!at_field_start()) {
            error_expected(parse_error::item, "attribute field");
            skip_member();
        } else {
            fields.push(parse_field(header));
        }
        if (pos_ == before) {
            advance();
        }
    }

    expect(TokenKind::RightBrace);
    item.fields = fields.finish(ast_.fields);
    return item;
}

ItemData Parser::parse_generator() {
    advance();

    FnItem item;
    item.is_generator = true;
    const std::uint32_t name_start = start_offset();
    item.name = expect_identifier();
    item.name_span = span_from(name_start);
    item.generics = parse_generic_params();
    expect(TokenKind::LeftParen);
    item.params = parse_params(item.receiver);
    expect(TokenKind::RightParen);
    if (item.receiver != Receiver::None) {
        error_expected(parse_error::receiver, "a generator without a receiver");
    }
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

ItemData Parser::parse_enum() {
    advance();

    EnumItem item;
    const std::uint32_t name_start = start_offset();
    item.name = expect_identifier();
    item.name_span = span_from(name_start);
    item.generics = parse_generic_params();
    item.conforms = parse_conformance();
    expect(TokenKind::LeftBrace);

    Scratch<Variant> variants(buffers_.variants);

    while (!at(TokenKind::RightBrace) && !at(TokenKind::EndOfFile)) {
        const std::size_t before = pos_;
        const List<Attr> attrs = parse_attrs();

        if (!at(TokenKind::Identifier)) {
            error_expected(parse_error::item, "enum variant");
            skip_member();
        } else {
            variants.push(parse_variant(attrs));
            if (!eat(TokenKind::Comma) && !at(TokenKind::RightBrace)) {
                error_expected(parse_error::expected, "`,` or `}`");
                skip_member();
            }
        }

        if (pos_ == before) {
            advance();
        }
    }

    expect(TokenKind::RightBrace);
    item.variants = variants.finish(ast_.variants);
    return item;
}

Variant Parser::parse_variant(List<Attr> attrs) {
    const std::uint32_t start =
        attrs.empty() ? start_offset() : ast_.attrs[attrs].front().span.start;

    Variant variant;
    variant.name_span = peek().span();
    variant.name = symbol_of(advance());
    variant.attrs = attrs;

    if (eat(TokenKind::LeftParen)) {
        variant.kind = VariantKind::Tuple;

        Scratch<TypeId> elements(buffers_.types);
        while (!at(TokenKind::RightParen) && !at(TokenKind::EndOfFile)) {
            elements.push(parse_type());

            if (!eat(TokenKind::Comma)) {
                break;
            }
        }

        expect(TokenKind::RightParen);
        variant.elements = elements.finish(ast_.type_lists);
    } else if (eat(TokenKind::LeftBrace)) {
        variant.kind = VariantKind::Struct;

        Scratch<Field> fields(buffers_.fields);
        while (!at(TokenKind::RightBrace) && !at(TokenKind::EndOfFile)) {
            const std::uint32_t field_start = start_offset();
            const std::uint32_t name_start = start_offset();
            const base::Symbol name = expect_identifier();
            expect(TokenKind::Colon);
            const TypeId type = parse_type();

            fields.push(
                Field{
                    .span = span_from(field_start),
                    .name = name,
                    .type = type,
                    .is_pub = false,
                    .name_span = span_from(name_start),
                    .attrs = {},
                }
            );

            if (!eat(TokenKind::Comma)) {
                break;
            }
        }

        expect(TokenKind::RightBrace);
        variant.fields = fields.finish(ast_.fields);
    }

    variant.span = span_from(start);
    return variant;
}

ItemData Parser::parse_interface() {
    advance();

    InterfaceItem item;
    const std::uint32_t name_start = start_offset();
    item.name = expect_identifier();
    item.name_span = span_from(name_start);
    item.generics = parse_generic_params();
    item.bounds = parse_conformance();
    expect(TokenKind::LeftBrace);
    item.methods = parse_method_list();
    expect(TokenKind::RightBrace);
    return item;
}

ItemData Parser::parse_extend() {
    advance();

    ExtendItem item;
    item.generics = parse_generic_params();
    item.target = parse_type();
    item.conforms = parse_conformance();
    expect(TokenKind::LeftBrace);
    item.methods = parse_method_list();
    expect(TokenKind::RightBrace);
    return item;
}

ItemData Parser::parse_const() {
    advance();

    ConstItem item;
    const std::uint32_t name_start = start_offset();
    item.name = expect_identifier();
    item.name_span = span_from(name_start);
    expect(TokenKind::Colon);
    item.type = parse_type();
    expect(TokenKind::Equal);
    item.value = parse_expr();
    expect(TokenKind::Semicolon);
    return item;
}

ItemData Parser::parse_type_alias(bool is_distinct) {
    expect(TokenKind::Type);

    TypeAliasItem item;
    item.is_distinct = is_distinct;
    const std::uint32_t name_start = start_offset();
    item.name = expect_identifier();
    item.name_span = span_from(name_start);
    expect(TokenKind::Equal);
    item.aliased = parse_type();
    expect(TokenKind::Semicolon);
    return item;
}

ItemData Parser::parse_test() {
    advance();

    TestItem item;
    if (at(TokenKind::String)) {
        item.name_span = peek().span();
        std::string decoded;
        decode_string(text_of(peek()), decoded);
        item.name = interner_.intern(decoded);
        advance();
    } else {
        error_expected(parse_error::expected, "test name string");
        item.name = error_symbol_;
    }

    item.body = parse_block();
    return item;
}

}
