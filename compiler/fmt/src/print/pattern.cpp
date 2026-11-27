#include "print/printer.hpp"

#include <type_traits>

namespace mosaic::fmt {

using front::TokenKind;

DocId Printer::print_pattern(front::PatternId id) {
    return std::visit(
        [&](const auto& node) -> DocId {
            using Node = std::decay_t<decltype(node)>;
            if constexpr (std::is_same_v<Node, front::WildcardPattern>) {
                return cursor_.take(TokenKind::Identifier);
            } else if constexpr (std::is_same_v<Node, front::BindingPattern>) {
                const std::size_t mark = arena_.mark();
                if (node.mode != front::BindingMode::Value) {
                    arena_.push(cursor_.take(TokenKind::Amp));
                }
                if (node.mode == front::BindingMode::RefMut || node.is_mut) {
                    arena_.push(cursor_.take(TokenKind::Mut));
                    arena_.push(space());
                }
                arena_.push(cursor_.take(TokenKind::Identifier));
                return arena_.concat_from(mark);
            } else if constexpr (std::is_same_v<Node, front::LiteralPattern>) {
                const std::size_t mark = arena_.mark();
                if (node.negated) {
                    arena_.push(cursor_.take(TokenKind::Minus));
                }
                arena_.push(cursor_.take_any());
                return arena_.concat_from(mark);
            } else if constexpr (std::is_same_v<Node, front::PathPattern>) {
                return print_path(node.segments);
            } else if constexpr (std::is_same_v<Node, front::VariantPattern>) {
                return print_variant_pattern(node);
            } else if constexpr (std::is_same_v<Node, front::StructPattern>) {
                if (starts_with_paren(ast_.patterns[id].span)) {
                    return print_tuple_pattern(node);
                }
                return print_struct_pattern(node);
            } else if constexpr (std::is_same_v<Node, front::OrPattern>) {
                const auto alternatives = ast_.pattern_lists[node.alternatives];
                const std::size_t mark = arena_.mark();
                for (std::size_t i = 0; i < alternatives.size(); ++i) {
                    if (i > 0) {
                        arena_.push(space());
                        arena_.push(cursor_.take(TokenKind::Pipe));
                        arena_.push(space());
                    }
                    arena_.push(print_pattern(alternatives[i]));
                }
                return arena_.concat_from(mark);
            } else {
                return arena_.nil();
            }
        },
        ast_.patterns[id].data
    );
}

DocId Printer::print_variant_pattern(const front::VariantPattern& node) {
    const auto elements = ast_.pattern_lists[node.elements];

    const std::size_t mark = arena_.mark();
    arena_.push(print_path(node.segments));
    arena_.push(print_list(
        ListSpec{
            .open = TokenKind::LeftParen,
            .close = TokenKind::RightParen,
            .shape = ListShape::Tight,
            .count = elements.size(),
        },
        [&](std::size_t index) {
            return print_pattern(elements[index]);
        }
    ));
    return arena_.concat_from(mark);
}

DocId Printer::print_tuple_pattern(const front::StructPattern& node) {
    const auto fields = ast_.field_patterns[node.fields];

    return print_list(
        ListSpec{
            .open = TokenKind::LeftParen,
            .close = TokenKind::RightParen,
            .shape = ListShape::Tight,
            .count = fields.size(),
        },
        [&](std::size_t index) {
            return print_pattern(fields[index].pattern);
        }
    );
}

DocId Printer::print_struct_pattern(const front::StructPattern& node) {
    const auto fields = ast_.field_patterns[node.fields];

    const std::size_t mark = arena_.mark();
    arena_.push(print_path(node.segments));
    arena_.push(space());
    arena_.push(print_list(
        ListSpec{
            .open = TokenKind::LeftBrace,
            .close = TokenKind::RightBrace,
            .shape = ListShape::Spaced,
            .count = fields.size() + (node.has_rest ? 1 : 0),
            .trailing_comma = !node.has_rest,
        },
        [&](std::size_t index) {
            if (index >= fields.size()) {
                return cursor_.take(TokenKind::DotDot);
            }

            const std::size_t field_mark = arena_.mark();
            arena_.push(cursor_.take(TokenKind::Identifier));
            if (cursor_.at(TokenKind::Colon)) {
                arena_.push(cursor_.take(TokenKind::Colon));
                arena_.push(space());
                arena_.push(print_pattern(fields[index].pattern));
            }
            return arena_.concat_from(field_mark);
        }
    ));
    return arena_.concat_from(mark);
}

}
