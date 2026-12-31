#include "print/printer.hpp"

#include <type_traits>

namespace mosaic::fmt {

using front::TokenKind;

DocId Printer::print_type(front::TypeId id) {
    const front::TypeData& data = ast_.types[id].data;

    if (std::holds_alternative<front::ArrayType>(data)) {
        return print_array_type(id);
    }

    return std::visit(
        [&](const auto& node) -> DocId {
            using Node = std::decay_t<decltype(node)>;
            if constexpr (std::is_same_v<Node, front::PathType>) {
                if (starts_with_paren(ast_.types[id].span)) {
                    return print_tuple_type(node);
                }
                const std::size_t mark = arena_.mark();
                arena_.push(print_path(node.segments));
                if (cursor_.at(TokenKind::Less)) {
                    arena_.push(print_generic_args(node.generics));
                }
                return arena_.concat_from(mark);
            } else if constexpr (std::is_same_v<Node, front::RefType>) {
                const std::size_t mark = arena_.mark();
                arena_.push(cursor_.take_ampersand());
                if (node.is_mut) {
                    arena_.push(cursor_.take(TokenKind::Mut));
                    arena_.push(space());
                }
                arena_.push(print_type(node.inner));
                return arena_.concat_from(mark);
            } else if constexpr (std::is_same_v<Node, front::RawType>) {
                const std::size_t mark = arena_.mark();
                arena_.push(cursor_.take(TokenKind::Identifier));
                arena_.push(cursor_.take(TokenKind::Less));
                arena_.push(print_type(node.inner));
                arena_.push(cursor_.take_closing_angle());
                return arena_.concat_from(mark);
            } else if constexpr (std::is_same_v<Node, front::FnPtrType>) {
                return print_fn_pointer(node);
            } else if constexpr (std::is_same_v<Node, front::ConstType>) {
                return print_expr(node.value);
            } else {
                return arena_.nil();
            }
        },
        data
    );
}

DocId Printer::print_tuple_type(const front::PathType& node) {
    return print_paren_types(node.generics);
}

bool Printer::starts_with_paren(base::Span span) const {
    return span.start < text_.size() && text_[span.start] == '(';
}

DocId Printer::print_array_type(front::TypeId id) {
    const std::size_t base = type_spine_.size();

    while (const auto* array = std::get_if<front::ArrayType>(&ast_.types[id].data)) {
        type_spine_.push_back(id);
        id = array->element;
    }

    DocId doc = print_type(id);

    while (type_spine_.size() > base) {
        const front::TypeId outer = type_spine_.back();
        type_spine_.pop_back();

        const auto& array = std::get<front::ArrayType>(ast_.types[outer].data);
        const std::size_t mark = arena_.mark();
        arena_.push(doc);
        arena_.push(cursor_.take(TokenKind::LeftBracket));
        arena_.push(print_expr(array.length));
        arena_.push(cursor_.take(TokenKind::RightBracket));
        doc = arena_.concat_from(mark);
    }
    return doc;
}

DocId Printer::print_fn_pointer(const front::FnPtrType& node) {
    const std::size_t mark = arena_.mark();
    arena_.push(cursor_.take(node.is_bound ? TokenKind::Identifier : TokenKind::Fn));
    arena_.push(print_paren_types(node.params));

    if (node.ret.valid()) {
        arena_.push(space());
        arena_.push(cursor_.take(TokenKind::Arrow));
        arena_.push(space());
        arena_.push(print_type(node.ret));
    }
    return arena_.concat_from(mark);
}

DocId Printer::print_type_list(front::List<front::TypeId> types) {
    const auto list = ast_.type_lists[types];

    const std::size_t mark = arena_.mark();
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (i > 0) {
            arena_.push(cursor_.take(TokenKind::Comma));
            arena_.push(space());
        }
        arena_.push(print_type(list[i]));
    }
    return arena_.concat_from(mark);
}

DocId Printer::print_paren_types(front::List<front::TypeId> types) {
    const auto list = ast_.type_lists[types];

    return print_list(
        ListSpec{
            .open = TokenKind::LeftParen,
            .close = TokenKind::RightParen,
            .shape = ListShape::Tight,
            .count = list.size(),
        },
        [&](std::size_t index) {
            return print_type(list[index]);
        }
    );
}

DocId Printer::print_generic_args(front::List<front::TypeId> args) {
    const auto list = ast_.type_lists[args];

    return print_list(
        ListSpec{
            .open = TokenKind::Less,
            .close = TokenKind::Greater,
            .shape = ListShape::Tight,
            .count = list.size(),
        },
        [&](std::size_t index) {
            return print_type(list[index]);
        }
    );
}

}
