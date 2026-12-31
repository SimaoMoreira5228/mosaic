#include "print/printer.hpp"

#include <type_traits>

namespace mosaic::fmt {

using front::TokenKind;

DocId Printer::print_item(front::ItemId id) {
    const front::Item& item = ast_.items[id];

    const std::size_t mark = arena_.mark();
    arena_.push(print_attrs(item.attrs));

    if (item.is_pub) {
        arena_.push(cursor_.take(TokenKind::Pub));
        arena_.push(space());
    }

    const DocId body = std::visit(
        [&](const auto& node) -> DocId {
            using Node = std::decay_t<decltype(node)>;
            if constexpr (std::is_same_v<Node, front::FnItem>) {
                return print_fn(node);
            } else if constexpr (std::is_same_v<Node, front::StructItem>) {
                return print_struct(item, node);
            } else if constexpr (std::is_same_v<Node, front::EnumItem>) {
                return print_enum(node);
            } else if constexpr (std::is_same_v<Node, front::InterfaceItem>) {
                return print_interface(item, node);
            } else if constexpr (std::is_same_v<Node, front::ExtendItem>) {
                return print_extend(item, node);
            } else if constexpr (std::is_same_v<Node, front::ConstItem>) {
                return print_const(node);
            } else if constexpr (std::is_same_v<Node, front::TypeAliasItem>) {
                return print_alias(node);
            } else if constexpr (std::is_same_v<Node, front::TestItem>) {
                return print_test(node);
            } else {
                return arena_.nil();
            }
        },
        item.data
    );

    arena_.push(body);
    return arena_.concat_from(mark);
}

DocId Printer::print_attrs(front::List<front::Attr> attrs) {
    const std::size_t mark = arena_.mark();
    for (const front::Attr& attr : ast_.attrs[attrs]) {
        arena_.push(print_attr(attr));
        arena_.push(arena_.hard_line());
    }
    return arena_.concat_from(mark);
}

DocId Printer::print_attr(const front::Attr& attr) {
    const std::size_t mark = arena_.mark();
    arena_.push(cursor_.take(TokenKind::At));
    arena_.push(cursor_.take(TokenKind::Identifier));
    while (cursor_.at(TokenKind::Dot)) {
        arena_.push(cursor_.take(TokenKind::Dot));
        arena_.push(cursor_.take(TokenKind::Identifier));
    }

    if (cursor_.at(TokenKind::LeftParen)) {
        arena_.push(print_call_args(attr.args));
    }
    return arena_.concat_from(mark);
}

DocId Printer::print_module_attrs(front::List<front::Attr> attrs) {
    const std::size_t mark = arena_.mark();
    bool first = true;

    for (const front::Attr& attr : ast_.attrs[attrs]) {
        if (!first) {
            arena_.push(arena_.hard_line());
        }
        first = false;

        arena_.push(print_attr(attr));
        arena_.push(cursor_.take(TokenKind::Semicolon));
    }

    return arena_.concat_from(mark);
}

DocId Printer::print_raw_attrs() {
    const std::size_t mark = arena_.mark();

    while (cursor_.at(TokenKind::At)) {
        arena_.push(cursor_.take(TokenKind::At));
        arena_.push(cursor_.take(TokenKind::Identifier));
        while (cursor_.at(TokenKind::Dot)) {
            arena_.push(cursor_.take(TokenKind::Dot));
            arena_.push(cursor_.take(TokenKind::Identifier));
        }

        if (cursor_.at(TokenKind::LeftParen)) {
            arena_.push(print_raw_arguments());
        }

        arena_.push(arena_.hard_line());
    }
    return arena_.concat_from(mark);
}

DocId Printer::print_raw_arguments() {
    const DocId open = cursor_.take(TokenKind::LeftParen);

    const std::size_t mark = arena_.mark();
    int depth = 0;
    while (!cursor_.at(TokenKind::EndOfFile) && (depth > 0 || !cursor_.at(TokenKind::RightParen))) {
        const TokenKind kind = cursor_.kind();
        arena_.push(cursor_.take_any());

        if (kind == TokenKind::LeftParen) {
            ++depth;
        } else if (kind == TokenKind::RightParen) {
            --depth;
        } else if (kind == TokenKind::Comma) {
            arena_.push(space());
        }
    }

    const DocId inner = arena_.concat_from(mark);
    const DocId dangling = cursor_.dangling(true, false);
    const DocId close = cursor_.take(TokenKind::RightParen);

    return arena_.group(arena_.concat(
        {open,
         arena_.indent(arena_.concat({arena_.soft_line(), inner, dangling})),
         arena_.soft_line(),
         close}
    ));
}

DocId Printer::print_fn(const front::FnItem& fn) {
    const std::size_t mark = arena_.mark();

    while (cursor_.at(TokenKind::Static) || cursor_.at(TokenKind::Unsafe) ||
           cursor_.at(TokenKind::Const)) {
        arena_.push(cursor_.take_any());
        arena_.push(space());
    }

    arena_.push(cursor_.take(fn.is_generator ? TokenKind::Generator : TokenKind::Fn));
    arena_.push(space());
    arena_.push(cursor_.take(TokenKind::Identifier));
    arena_.push(print_generic_params(fn.generics));
    arena_.push(print_params(fn));

    if (fn.ret.valid()) {
        arena_.push(space());
        arena_.push(cursor_.take(TokenKind::Arrow));
        arena_.push(space());
        arena_.push(print_type(fn.ret));
    }

    if (!fn.body.valid()) {
        arena_.push(cursor_.take(TokenKind::Semicolon));
        return arena_.concat_from(mark);
    }

    arena_.push(space());
    arena_.push(print_block(fn.body, BlockStyle::Preserved));
    return arena_.concat_from(mark);
}

DocId Printer::print_generic_params(front::List<front::GenericParam> params) {
    if (!cursor_.at(TokenKind::Less)) {
        return arena_.nil();
    }

    const auto list = ast_.generic_params[params];
    return print_list(
        ListSpec{
            .open = TokenKind::Less,
            .close = TokenKind::Greater,
            .shape = ListShape::Tight,
            .count = list.size(),
        },
        [&](std::size_t index) {
            const front::GenericParam& param = list[index];
            const std::size_t mark = arena_.mark();
            if (param.is_const) {
                arena_.push(cursor_.take(TokenKind::Const));
                arena_.push(space());
            }
            arena_.push(cursor_.take(TokenKind::Identifier));

            if (cursor_.at(TokenKind::Colon)) {
                arena_.push(cursor_.take(TokenKind::Colon));
                arena_.push(space());
                if (param.is_const) {
                    arena_.push(print_type(param.type));
                } else {
                    arena_.push(print_bounds(param.bounds));
                }
            }
            return arena_.concat_from(mark);
        }
    );
}

DocId Printer::print_bounds(front::List<front::TypeId> bounds) {
    const auto list = ast_.type_lists[bounds];

    const std::size_t mark = arena_.mark();
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (i > 0) {
            arena_.push(space());
            arena_.push(cursor_.take(TokenKind::Plus));
            arena_.push(space());
        }
        arena_.push(print_type(list[i]));
    }
    return arena_.concat_from(mark);
}

DocId Printer::print_conformance(front::List<front::TypeId> types) {
    if (!cursor_.at(TokenKind::Colon)) {
        return arena_.nil();
    }

    const std::size_t mark = arena_.mark();
    arena_.push(space());
    arena_.push(cursor_.take(TokenKind::Colon));
    arena_.push(space());
    arena_.push(print_type_list(types));
    return arena_.concat_from(mark);
}

DocId Printer::print_receiver(front::Receiver receiver) {
    const std::size_t mark = arena_.mark();

    switch (receiver) {
    case front::Receiver::None:
        break;
    case front::Receiver::Value:
        arena_.push(cursor_.take(TokenKind::SelfValue));
        break;
    case front::Receiver::Ref:
        arena_.push(cursor_.take(TokenKind::Amp));
        arena_.push(cursor_.take(TokenKind::SelfValue));
        break;
    case front::Receiver::RefMut:
        arena_.push(cursor_.take(TokenKind::Amp));
        arena_.push(cursor_.take(TokenKind::Mut));
        arena_.push(space());
        arena_.push(cursor_.take(TokenKind::SelfValue));
        break;
    }
    return arena_.concat_from(mark);
}

DocId Printer::print_params(const front::FnItem& fn) {
    const auto params = ast_.params[fn.params];
    const std::size_t offset = fn.receiver == front::Receiver::None ? 0 : 1;

    return print_list(
        ListSpec{
            .open = TokenKind::LeftParen,
            .close = TokenKind::RightParen,
            .shape = ListShape::Tight,
            .count = params.size() + offset,
        },
        [&](std::size_t index) {
            if (index < offset) {
                return print_receiver(fn.receiver);
            }

            const std::size_t mark = arena_.mark();
            const front::Param& param = params[index - offset];
            arena_.push(cursor_.take(TokenKind::Identifier));
            arena_.push(cursor_.take(TokenKind::Colon));
            arena_.push(space());
            arena_.push(print_type(param.type));
            if (param.default_value.valid()) {
                arena_.push(space());
                arena_.push(cursor_.take(TokenKind::Equal));
                arena_.push(space());
                arena_.push(print_expr(param.default_value));
            }
            return arena_.concat_from(mark);
        }
    );
}

DocId Printer::print_field_declaration(const front::Field& field) {
    const std::size_t mark = arena_.mark();
    arena_.push(cursor_.take(TokenKind::Identifier));
    arena_.push(cursor_.take(TokenKind::Colon));
    arena_.push(space());
    arena_.push(print_type(field.type));
    return arena_.concat_from(mark);
}

DocId Printer::print_field(const front::Field& field) {
    const std::size_t mark = arena_.mark();
    arena_.push(print_raw_attrs());

    if (cursor_.at(TokenKind::Pub)) {
        arena_.push(cursor_.take(TokenKind::Pub));
        arena_.push(space());
    }

    arena_.push(print_field_declaration(field));
    arena_.push(cursor_.take(TokenKind::Semicolon));
    return arena_.concat_from(mark);
}

DocId Printer::print_struct(const front::Item& item, const front::StructItem& node) {
    const std::size_t mark = arena_.mark();
    arena_.push(cursor_.take(node.is_attribute ? TokenKind::Attribute : TokenKind::Struct));
    arena_.push(space());
    arena_.push(cursor_.take(TokenKind::Identifier));
    arena_.push(print_generic_params(node.generics));
    if (!node.is_attribute) {
        arena_.push(print_conformance(node.conforms));
    }
    arena_.push(space());
    arena_.push(print_members(item, ast_.fields[node.fields], ast_.item_lists[node.methods]));
    return arena_.concat_from(mark);
}

DocId Printer::print_interface(const front::Item& item, const front::InterfaceItem& node) {
    const std::size_t mark = arena_.mark();
    arena_.push(cursor_.take(TokenKind::Interface));
    arena_.push(space());
    arena_.push(cursor_.take(TokenKind::Identifier));
    arena_.push(print_generic_params(node.generics));
    arena_.push(print_conformance(node.bounds));
    arena_.push(space());
    arena_.push(print_members(item, {}, ast_.item_lists[node.methods]));
    return arena_.concat_from(mark);
}

DocId Printer::print_extend(const front::Item& item, const front::ExtendItem& node) {
    const std::size_t mark = arena_.mark();
    arena_.push(cursor_.take(TokenKind::Extend));
    arena_.push(print_generic_params(node.generics));
    arena_.push(space());
    arena_.push(print_type(node.target));
    arena_.push(print_conformance(node.conforms));
    arena_.push(space());
    arena_.push(print_members(item, {}, ast_.item_lists[node.methods]));
    return arena_.concat_from(mark);
}

DocId Printer::print_enum(const front::EnumItem& node) {
    const auto variants = ast_.variants[node.variants];

    const std::size_t mark = arena_.mark();
    arena_.push(cursor_.take(TokenKind::Enum));
    arena_.push(space());
    arena_.push(cursor_.take(TokenKind::Identifier));
    arena_.push(print_generic_params(node.generics));
    arena_.push(print_conformance(node.conforms));
    arena_.push(space());
    arena_.push(print_list(
        ListSpec{
            .open = TokenKind::LeftBrace,
            .close = TokenKind::RightBrace,
            .shape = ListShape::Spaced,
            .count = variants.size(),
        },
        [&](std::size_t index) {
            return print_variant(variants[index]);
        }
    ));
    return arena_.concat_from(mark);
}

DocId Printer::print_variant(const front::Variant& variant) {
    const std::size_t mark = arena_.mark();
    arena_.push(print_raw_attrs());
    arena_.push(cursor_.take(TokenKind::Identifier));

    if (variant.kind == front::VariantKind::Tuple) {
        arena_.push(print_paren_types(variant.elements));
    } else if (variant.kind == front::VariantKind::Struct) {
        const auto fields = ast_.fields[variant.fields];
        arena_.push(space());
        arena_.push(print_list(
            ListSpec{
                .open = TokenKind::LeftBrace,
                .close = TokenKind::RightBrace,
                .shape = ListShape::Spaced,
                .count = fields.size(),
            },
            [&](std::size_t index) {
                return print_field_declaration(fields[index]);
            }
        ));
    }
    return arena_.concat_from(mark);
}

DocId Printer::print_const(const front::ConstItem& node) {
    const std::size_t mark = arena_.mark();
    arena_.push(cursor_.take(TokenKind::Const));
    arena_.push(space());
    arena_.push(cursor_.take(TokenKind::Identifier));
    arena_.push(cursor_.take(TokenKind::Colon));
    arena_.push(space());
    arena_.push(print_type(node.type));
    arena_.push(space());
    arena_.push(cursor_.take(TokenKind::Equal));
    arena_.push(space());
    arena_.push(print_value(node.value));
    arena_.push(cursor_.take(TokenKind::Semicolon));
    return arena_.concat_from(mark);
}

DocId Printer::print_alias(const front::TypeAliasItem& node) {
    const std::size_t mark = arena_.mark();

    if (node.is_distinct) {
        arena_.push(cursor_.take(TokenKind::Distinct));
        arena_.push(space());
    }

    arena_.push(cursor_.take(TokenKind::Type));
    arena_.push(space());
    arena_.push(cursor_.take(TokenKind::Identifier));
    arena_.push(space());
    arena_.push(cursor_.take(TokenKind::Equal));
    arena_.push(space());
    arena_.push(print_type(node.aliased));
    arena_.push(cursor_.take(TokenKind::Semicolon));
    return arena_.concat_from(mark);
}

DocId Printer::print_test(const front::TestItem& node) {
    const std::size_t mark = arena_.mark();
    arena_.push(cursor_.take(TokenKind::Test));
    arena_.push(space());
    arena_.push(cursor_.take(TokenKind::String));
    arena_.push(space());
    arena_.push(print_block(node.body, BlockStyle::Preserved));
    return arena_.concat_from(mark);
}

}
