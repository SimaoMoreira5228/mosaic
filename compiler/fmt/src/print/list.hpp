#pragma once

#include <utility>

#include "print/printer.hpp"

namespace mosaic::fmt {

template <typename Element> DocId Printer::print_list(const ListSpec& spec, Element&& element) {
    const bool spaced = spec.shape == ListShape::Spaced;
    const DocId edge = spaced ? arena_.line() : arena_.soft_line();

    const DocId open = cursor_.take(spec.open);

    if (spec.count == 0) {
        const DocId dangling = cursor_.dangling(false, true);
        const DocId close = spec.close == front::TokenKind::Greater ? cursor_.take_closing_angle()
                                                                    : cursor_.take(spec.close);
        if (arena_.is_nil(dangling)) {
            return arena_.concat({open, close});
        }
        return arena_.concat({open, arena_.indent(dangling), arena_.hard_line(), close});
    }

    const std::size_t mark = arena_.mark();
    for (std::size_t i = 0; i < spec.count; ++i) {
        if (i > 0) {
            arena_.push(arena_.line());
        }

        arena_.push(element(i));
        if (i + 1 < spec.count) {
            arena_.push(cursor_.take(front::TokenKind::Comma));
        }
    }

    bool magic = false;
    if (cursor_.at(front::TokenKind::Comma)) {
        magic = true;
        arena_.push(cursor_.skip(front::TokenKind::Comma));
    }

    if (spec.trailing_comma) {
        arena_.push(arena_.if_break(comma_, arena_.nil()));
    }
    arena_.push(cursor_.dangling(true, false));
    const DocId body = arena_.concat_from(mark);

    const DocId close = spec.close == front::TokenKind::Greater ? cursor_.take_closing_angle()
                                                                : cursor_.take(spec.close);

    const DocId inner =
        arena_.concat({open, arena_.indent(arena_.concat({edge, body})), edge, close});
    if (magic) {
        return arena_.group(arena_.concat({arena_.break_parent(), inner}));
    }
    return arena_.group(inner);
}

}
