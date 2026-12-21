#include "literal/text.hpp"
#include "parser/parser.hpp"

namespace mosaic::front {

void Parser::parse_module() {
    ast_.module.span.start = 0;

    if (at(TokenKind::At)) {
        const std::size_t before = pos_;
        ast_.module.attrs = parse_attrs();
        if (!at(TokenKind::Module)) {
            pos_ = before;
            ast_.module.attrs = {};
        }
    }

    if (at(TokenKind::Module)) {
        parse_module_declaration();
    }

    if (ast_.module.has_declaration) {
        ast_.module.post_attrs = parse_module_attrs();
    }

    Scratch<Import> imports(buffers_.imports);
    Scratch<ItemId> items(buffers_.items);

    while (!at(TokenKind::EndOfFile)) {
        const std::size_t before = pos_;

        const bool published = at(TokenKind::Pub) && kind_at(1) == TokenKind::Import;
        if (at(TokenKind::Import) || published) {
            if (published) {
                advance();
            }
            Import import = parse_import();
            import.is_pub = published;
            imports.push(import);
        } else {
            items.push(parse_item());
        }

        if (pos_ == before) {
            advance();
        }
    }

    ast_.module.imports = imports.finish(ast_.imports);
    ast_.module.items = items.finish(ast_.item_lists);
    ast_.module.span.end = static_cast<std::uint32_t>(text_.size());
}

void Parser::parse_module_declaration() {
    advance();
    ast_.module.has_declaration = true;
    ast_.module.path = parse_path();

    expect(TokenKind::Semicolon);
}

bool Parser::at_module_attr() const {
    if (!at(TokenKind::At) || kind_at(1) != TokenKind::Identifier) {
        return false;
    }

    std::size_t ahead = 2;
    while (kind_at(ahead) == TokenKind::Dot && kind_at(ahead + 1) == TokenKind::Identifier) {
        ahead += 2;
    }
    if (kind_at(ahead) == TokenKind::LeftParen) {
        std::size_t depth = 0;
        while (kind_at(ahead) != TokenKind::EndOfFile) {
            const TokenKind kind = kind_at(ahead);
            if (kind == TokenKind::LeftParen) {
                ++depth;
            } else if (kind == TokenKind::RightParen) {
                --depth;
                if (depth == 0) {
                    ++ahead;
                    break;
                }
            }
            ++ahead;
        }
    }

    return kind_at(ahead) == TokenKind::Semicolon;
}

List<Attr> Parser::parse_module_attrs() {
    Scratch<Attr> attrs(buffers_.attrs);

    while (at_module_attr()) {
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

        expect(TokenKind::Semicolon);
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

List<base::Symbol> Parser::parse_path() {
    Scratch<base::Symbol> segments(buffers_.symbols);
    segments.push(expect_identifier());

    while (at(TokenKind::Dot) && kind_at(1) == TokenKind::Identifier) {
        advance();
        segments.push(symbol_of(advance()));
    }

    return segments.finish(ast_.symbol_lists);
}

Import Parser::parse_import() {
    const std::uint32_t start = start_offset();
    advance();

    Import import;
    const bool is_c = at_identifier("c") && kind_at(1) == TokenKind::String;
    if (is_c) {
        advance();
        import.is_c = true;

        if (!at(TokenKind::String)) {
            error_expected(parse_error::expected, "string literal");
        } else {
            std::string decoded;
            decode_string(text_of(peek()), decoded);
            import.header = interner_.intern(decoded);
            advance();
        }
    } else {
        import.path = parse_path();
    }

    if (is_c && at_identifier("with") && kind_at(1) == TokenKind::String) {
        advance();
        std::string decoded;
        decode_string(text_of(peek()), decoded);
        import.with_source = interner_.intern(decoded);
        advance();
    }

    if (eat(TokenKind::As)) {
        import.alias = expect_identifier();
    }

    if (at_identifier("strip_prefix") && kind_at(1) == TokenKind::LeftParen) {
        advance();
        advance();
        if (at(TokenKind::String)) {
            std::string decoded;
            decode_string(text_of(peek()), decoded);
            import.strip_prefix = interner_.intern(decoded);
            advance();
        } else {
            error_expected(parse_error::expected, "string literal");
        }
        expect(TokenKind::RightParen);
    }

    expect(TokenKind::Semicolon);

    import.span = span_from(start);
    return import;
}

}
