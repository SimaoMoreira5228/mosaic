#include "print/printer.hpp"

namespace mosaic::fmt {

using front::TokenKind;

bool Printer::is_complex_member(front::ItemId id) const {
    const auto* fn = std::get_if<front::FnItem>(&ast_.items[id].data);
    if (fn == nullptr || !fn->body.valid()) {
        return false;
    }

    const auto* block = std::get_if<front::BlockExpr>(&ast_.exprs[fn->body].data);
    return block != nullptr && !is_compact_body(*block);
}

DocId Printer::print_members(
    const front::Item& owner,
    std::span<const front::Field> fields,
    std::span<const front::ItemId> methods
) {
    const std::uint32_t brace_start = cursor_.peek().start;
    const DocId open = cursor_.take(TokenKind::LeftBrace);

    std::size_t next_field = 0;
    std::size_t next_method = 0;
    bool previous_complex = false;
    std::size_t count = 0;

    const std::size_t mark = arena_.mark();
    while (next_field < fields.size() || next_method < methods.size()) {
        const bool is_field = next_method == methods.size() ||
            (next_field < fields.size() &&
             fields[next_field].span.start < ast_.items[methods[next_method]].span.start);

        const bool blank = cursor_.blank_before();
        bool complex = false;
        DocId entry;

        if (is_field) {
            entry = print_field(fields[next_field]);
            ++next_field;
        } else {
            complex = is_complex_member(methods[next_method]);
            entry = print_item(methods[next_method]);
            ++next_method;
        }

        if (count > 0) {
            arena_.push(arena_.line());
            if (blank || complex || previous_complex) {
                arena_.push(arena_.hard_line());
            }
        }

        arena_.push(entry);
        previous_complex = complex;
        ++count;
    }

    arena_.push(cursor_.dangling(count > 0, true));
    const DocId body = arena_.concat_from(mark);
    const DocId close = cursor_.take(TokenKind::RightBrace);

    if (arena_.is_nil(body)) {
        return arena_.concat({open, close});
    }

    if (count == 0) {
        return arena_.concat({open, arena_.indent(body), arena_.hard_line(), close});
    }

    const bool expanded = cursor_.spans_lines(brace_start, owner.span.end);
    const DocId inner = arena_.concat(
        {open, arena_.indent(arena_.concat({arena_.line(), body})), arena_.line(), close}
    );

    if (expanded) {
        return arena_.group(arena_.concat({arena_.break_parent(), inner}));
    }
    return arena_.group(inner);
}

}
