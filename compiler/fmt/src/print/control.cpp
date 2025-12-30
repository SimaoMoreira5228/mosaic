#include "print/printer.hpp"

#include <type_traits>

namespace mosaic::fmt {

using front::TokenKind;

DocId Printer::print_control(front::ExprId id) {
    return std::visit(
        [&](const auto& node) -> DocId {
            using Node = std::decay_t<decltype(node)>;
            if constexpr (std::is_same_v<Node, front::IfExpr>) {
                return print_if(node);
            } else if constexpr (std::is_same_v<Node, front::MatchExpr>) {
                return print_match(node);
            } else if constexpr (std::is_same_v<Node, front::WhileExpr>) {
                return print_while(node);
            } else if constexpr (std::is_same_v<Node, front::ForExpr>) {
                return print_for(node);
            } else if constexpr (std::is_same_v<Node, front::LoopExpr>) {
                return print_loop(node);
            } else {
                return arena_.nil();
            }
        },
        ast_.exprs[id].data
    );
}

DocId Printer::print_label(std::optional<base::Symbol> label) {
    if (!label) {
        return arena_.nil();
    }

    const std::size_t mark = arena_.mark();
    arena_.push(cursor_.take(TokenKind::Label));
    arena_.push(cursor_.take(TokenKind::Colon));
    arena_.push(space());
    return arena_.concat_from(mark);
}

DocId Printer::print_condition_head(
    TokenKind keyword,
    front::PatternId pattern,
    front::ExprId condition
) {
    const DocId head = cursor_.take(keyword);
    const std::size_t mark = arena_.mark();
    arena_.push(space());

    if (pattern.valid()) {
        arena_.push(cursor_.take(TokenKind::Let));
        arena_.push(space());
        arena_.push(print_pattern(pattern));
        arena_.push(space());
        arena_.push(cursor_.take(TokenKind::Equal));
        arena_.push(space());
    }

    arena_.push(print_expr_with(condition, true));
    const bool open = open_chain_;
    open_chain_ = false;

    if (open) {
        arena_.push(arena_.if_break(arena_.hard_line(), space()));
        header_group_ = arena_.group(arena_.concat_from(mark));
        return concat2(head, header_group_);
    }

    arena_.push(space());
    header_group_ = DocId{};
    return concat2(head, arena_.concat_from(mark));
}

DocId Printer::print_if(const front::IfExpr& node) {
    const std::size_t mark = arena_.mark();
    arena_.push(print_condition_head(TokenKind::If, node.pattern, node.condition));
    arena_.push(print_block(node.then_branch, BlockStyle::Preserved, header_group_));

    if (node.else_branch.valid()) {
        arena_.push(space());
        arena_.push(cursor_.take(TokenKind::Else));
        arena_.push(space());

        const front::ExprData& data = ast_.exprs[node.else_branch].data;
        if (const auto* chained = std::get_if<front::IfExpr>(&data)) {
            arena_.push(print_if(*chained));
        } else {
            arena_.push(print_block(node.else_branch, BlockStyle::Preserved));
        }
    }
    return arena_.concat_from(mark);
}

DocId Printer::print_while(const front::WhileExpr& node) {
    const std::size_t mark = arena_.mark();
    arena_.push(print_label(node.label));
    arena_.push(print_condition_head(TokenKind::While, node.pattern, node.condition));
    arena_.push(print_block(node.body, BlockStyle::Preserved, header_group_));
    return arena_.concat_from(mark);
}

DocId Printer::print_for(const front::ForExpr& node) {
    const std::size_t mark = arena_.mark();
    arena_.push(print_label(node.label));
    arena_.push(cursor_.take(TokenKind::For));
    arena_.push(space());
    arena_.push(print_pattern(node.pattern));
    arena_.push(space());
    arena_.push(cursor_.take(TokenKind::In));
    arena_.push(space());
    arena_.push(print_expr(node.iterable));
    arena_.push(space());
    arena_.push(print_block(node.body, BlockStyle::Preserved));
    return arena_.concat_from(mark);
}

DocId Printer::print_loop(const front::LoopExpr& node) {
    const std::size_t mark = arena_.mark();
    arena_.push(print_label(node.label));
    arena_.push(cursor_.take(TokenKind::Loop));
    arena_.push(space());
    arena_.push(print_block(node.body, BlockStyle::Preserved));
    return arena_.concat_from(mark);
}

DocId Printer::print_match(const front::MatchExpr& node) {
    const auto arms = ast_.match_arms[node.arms];

    const std::size_t head_mark = arena_.mark();
    arena_.push(cursor_.take(TokenKind::Match));
    arena_.push(space());
    arena_.push(print_expr(node.scrutinee));
    arena_.push(space());
    arena_.push(cursor_.take(TokenKind::LeftBrace));
    const DocId head = arena_.concat_from(head_mark);

    const std::size_t mark = arena_.mark();
    for (std::size_t i = 0; i < arms.size(); ++i) {
        const bool blank = cursor_.blank_before();
        arena_.push(arena_.hard_line());
        if (i > 0 && blank) {
            arena_.push(arena_.hard_line());
        }
        arena_.push(print_match_arm(arms[i]));
    }

    arena_.push(cursor_.dangling(!arms.empty(), true));
    const DocId body = arena_.concat_from(mark);
    const DocId close = cursor_.take(TokenKind::RightBrace);

    if (arena_.is_nil(body)) {
        return arena_.concat({head, close});
    }
    return arena_.concat({head, arena_.indent(body), arena_.hard_line(), close});
}

DocId Printer::print_match_arm(const front::MatchArm& arm) {
    const std::size_t mark = arena_.mark();
    arena_.push(print_pattern(arm.pattern));

    if (arm.guard.valid()) {
        arena_.push(space());
        arena_.push(cursor_.take(TokenKind::If));
        arena_.push(space());
        arena_.push(print_expr(arm.guard));
    }

    arena_.push(space());
    arena_.push(cursor_.take(TokenKind::FatArrow));

    const DocId body = print_expr(arm.body);
    if (is_block_like(arm.body) || arena_.node(body).forced) {
        arena_.push(space());
        arena_.push(body);
    } else {
        arena_.push(arena_.group(arena_.indent(arena_.concat({arena_.line(), body}))));
    }

    if (is_block_like(arm.body)) {
        if (cursor_.at(TokenKind::Comma)) {
            arena_.push(cursor_.skip(TokenKind::Comma));
        }
        return arena_.concat_from(mark);
    }

    if (cursor_.at(TokenKind::Comma)) {
        arena_.push(cursor_.take(TokenKind::Comma));
    } else {
        arena_.push(comma_);
    }
    return arena_.concat_from(mark);
}

DocId Printer::print_jump(const front::Expr& expr) {
    const std::size_t mark = arena_.mark();

    if (const auto* ret = std::get_if<front::ReturnExpr>(&expr.data)) {
        arena_.push(cursor_.take(TokenKind::Return));
        if (ret->value.valid()) {
            arena_.push(space());
            arena_.push(print_expr(ret->value));
        }
    } else if (const auto* brk = std::get_if<front::BreakExpr>(&expr.data)) {
        arena_.push(cursor_.take(TokenKind::Break));
        if (brk->label) {
            arena_.push(space());
            arena_.push(cursor_.take(TokenKind::Label));
        }
        if (brk->value.valid()) {
            arena_.push(space());
            arena_.push(print_expr(brk->value));
        }
    } else if (const auto* cont = std::get_if<front::ContinueExpr>(&expr.data)) {
        arena_.push(cursor_.take(TokenKind::Continue));
        if (cont->label) {
            arena_.push(space());
            arena_.push(cursor_.take(TokenKind::Label));
        }
    }
    return arena_.concat_from(mark);
}

}
