#include "print/printer.hpp"

#include <type_traits>

namespace mosaic::fmt {

using front::TokenKind;

bool Printer::is_block_like(front::ExprId id) const {
    const front::ExprData& data = ast_.exprs[id].data;
    return std::holds_alternative<front::BlockExpr>(data) ||
        std::holds_alternative<front::IfExpr>(data) ||
        std::holds_alternative<front::MatchExpr>(data) ||
        std::holds_alternative<front::LoopExpr>(data) ||
        std::holds_alternative<front::WhileExpr>(data) ||
        std::holds_alternative<front::ForExpr>(data);
}

bool Printer::is_simple_entry(front::StmtId id) const {
    return std::visit(
        [&](const auto& node) -> bool {
            using Node = std::decay_t<decltype(node)>;
            if constexpr (std::is_same_v<Node, front::ExprStmt>) {
                return !is_block_like(node.expr);
            } else if constexpr (std::is_same_v<Node, front::LetStmt>) {
                return !node.init.valid() || !is_block_like(node.init);
            } else if constexpr (std::is_same_v<Node, front::DeferStmt>) {
                return !is_block_like(node.body);
            } else {
                return false;
            }
        },
        ast_.stmts[id].data
    );
}

bool Printer::is_compact_body(const front::BlockExpr& block) const {
    const auto statements = ast_.stmt_lists[block.statements];
    const std::size_t count = statements.size() + (block.tail.valid() ? 1 : 0);

    if (count == 0) {
        return true;
    }
    if (count > 1) {
        return false;
    }

    if (block.tail.valid()) {
        return !is_block_like(block.tail);
    }
    return is_simple_entry(statements[0]);
}

DocId Printer::print_block(front::ExprId id, BlockStyle style, DocId header) {
    const front::Expr& expr = ast_.exprs[id];
    const auto& block = std::get<front::BlockExpr>(expr.data);

    const std::size_t mark = arena_.mark();
    if (block.is_unsafe) {
        arena_.push(cursor_.take(TokenKind::Unsafe));
        arena_.push(space());
    }

    const std::uint32_t open_start = cursor_.peek().start;
    const DocId head = cursor_.take(TokenKind::LeftBrace);
    arena_.push(print_block_body(block, open_start, expr.span.end, head, style, false, header));
    return arena_.concat_from(mark);
}

DocId Printer::print_closure(front::ExprId id) {
    const auto& node = std::get<front::ClosureExpr>(ast_.exprs[id].data);
    const front::Expr& body = ast_.exprs[node.body];
    const auto& block = std::get<front::BlockExpr>(body.data);
    const auto params = ast_.symbol_lists[node.params];

    const std::size_t mark = arena_.mark();
    if (node.is_move) {
        arena_.push(cursor_.take(TokenKind::Identifier));
        arena_.push(space());
    }

    const std::uint32_t open_start = cursor_.peek().start;
    arena_.push(cursor_.take(TokenKind::LeftBrace));

    if (!params.empty()) {
        arena_.push(space());
        for (std::size_t i = 0; i < params.size(); ++i) {
            if (i > 0) {
                arena_.push(cursor_.take(TokenKind::Comma));
                arena_.push(space());
            }
            arena_.push(cursor_.take(TokenKind::Identifier));
        }
        arena_.push(space());
        arena_.push(cursor_.take(TokenKind::FatArrow));
    }

    const DocId head = arena_.concat_from(mark);
    return print_block_body(
        block,
        open_start,
        body.span.end,
        head,
        BlockStyle::Closure,
        !params.empty(),
        DocId{}
    );
}

DocId Printer::print_stray_semicolons() {
    const std::size_t mark = arena_.mark();
    while (cursor_.at(TokenKind::Semicolon)) {
        arena_.push(cursor_.skip(TokenKind::Semicolon));
    }
    return arena_.concat_from(mark);
}

DocId Printer::print_block_body(
    const front::BlockExpr& block,
    std::uint32_t open_start,
    std::uint32_t close_end,
    DocId head,
    BlockStyle style,
    bool padded,
    DocId header
) {
    const auto statements = ast_.stmt_lists[block.statements];
    const std::size_t count = statements.size() + (block.tail.valid() ? 1 : 0);

    const bool one_line = !cursor_.spans_lines(open_start, close_end);
    bool compact = false;
    if (count <= 1) {
        switch (style) {
        case BlockStyle::Preserved:
            compact = one_line;
            break;
        case BlockStyle::Closure:
            compact = one_line || is_compact_body(block);
            break;
        }
    }

    std::size_t entries = 0;
    const std::size_t mark = arena_.mark();

    const auto add_entry = [&](bool blank, DocId doc) {
        if (arena_.is_nil(doc)) {
            return;
        }

        if (entries > 0) {
            arena_.push(arena_.hard_line());
            if (blank) {
                arena_.push(arena_.hard_line());
            }
        }
        arena_.push(doc);
        ++entries;
    };

    const auto add_strays = [&]() {
        const bool blank = cursor_.blank_before();
        add_entry(blank, print_stray_semicolons());
    };

    for (const front::StmtId statement : statements) {
        add_strays();

        const bool blank = cursor_.blank_before();
        add_entry(blank, print_statement(statement));
    }

    add_strays();
    if (block.tail.valid()) {
        const bool blank = cursor_.blank_before();
        add_entry(blank, print_expr(block.tail));
    }
    add_strays();

    arena_.push(cursor_.dangling(entries > 0, true));
    const DocId body = arena_.concat_from(mark);
    const DocId close = cursor_.take(TokenKind::RightBrace);

    if (arena_.is_nil(body)) {
        if (padded) {
            return arena_.concat({head, space(), close});
        }
        return arena_.concat({head, close});
    }

    if (entries == 0) {
        return arena_.concat({head, arena_.indent(body), arena_.hard_line(), close});
    }

    const DocId expanded = arena_.concat(
        {head, arena_.indent(arena_.concat({arena_.hard_line(), body})), arena_.hard_line(), close}
    );
    if (!compact) {
        return expanded;
    }

    const DocId flat = arena_.group(arena_.concat(
        {head, arena_.indent(arena_.concat({arena_.line(), body})), arena_.line(), close}
    ));
    if (header.value == 0) {
        return flat;
    }
    return arena_.if_break_of(header, expanded, flat);
}

DocId Printer::print_statement(front::StmtId id) {
    return std::visit(
        [&](const auto& node) -> DocId {
            using Node = std::decay_t<decltype(node)>;
            if constexpr (std::is_same_v<Node, front::LetStmt>) {
                return print_let(node);
            } else if constexpr (std::is_same_v<Node, front::DeferStmt>) {
                return print_defer(node);
            } else if constexpr (std::is_same_v<Node, front::ExprStmt>) {
                const std::size_t mark = arena_.mark();
                arena_.push(print_expr(node.expr));
                arena_.push(print_terminator(node.expr));
                return arena_.concat_from(mark);
            } else {
                return print_item(node.item);
            }
        },
        ast_.stmts[id].data
    );
}

DocId Printer::print_terminator(front::ExprId expr) {
    if (!is_block_like(expr) || cursor_.at(TokenKind::Semicolon)) {
        return cursor_.take(TokenKind::Semicolon);
    }
    return arena_.nil();
}

DocId Printer::print_let(const front::LetStmt& node) {
    const std::size_t mark = arena_.mark();
    arena_.push(cursor_.take_any());
    arena_.push(space());
    arena_.push(print_pattern(node.pattern));

    if (node.type.valid()) {
        arena_.push(cursor_.take(TokenKind::Colon));
        arena_.push(space());
        arena_.push(print_type(node.type));
    }

    if (node.init.valid()) {
        arena_.push(space());
        arena_.push(cursor_.take(TokenKind::Equal));
        arena_.push(space());
        arena_.push(print_value(node.init));
    }

    for (const front::Attr& attr : ast_.attrs[node.attrs]) {
        arena_.push(space());
        arena_.push(print_attr(attr));
    }

    arena_.push(cursor_.take(TokenKind::Semicolon));
    return arena_.concat_from(mark);
}

DocId Printer::print_defer(const front::DeferStmt& node) {
    const std::size_t mark = arena_.mark();
    arena_.push(cursor_.take_any());
    arena_.push(space());
    arena_.push(print_expr(node.body));
    arena_.push(print_terminator(node.body));
    return arena_.concat_from(mark);
}

}
