#include <variant>

#include "resolve/item/resolver.hpp"

namespace mosaic::sema {

void Resolver::resolve_block(const front::BlockExpr& block) {
    scope_.push();

    for (const front::StmtId id : ast().stmt_lists[block.statements]) {
        resolve_stmt(id);
    }
    resolve_expr(block.tail);

    scope_.pop();
}

void Resolver::resolve_stmt(front::StmtId id) {
    const front::Stmt& stmt = ast().stmts[id];

    if (const auto* let = std::get_if<front::LetStmt>(&stmt.data)) {
        resolve_let(*let);
    } else if (const auto* defer = std::get_if<front::DeferStmt>(&stmt.data)) {
        resolve_expr(defer->body);
    } else if (const auto* expr = std::get_if<front::ExprStmt>(&stmt.data)) {
        resolve_expr(expr->expr);
    }
}

void Resolver::resolve_let(const front::LetStmt& let) {
    resolve_type(let.type);
    resolve_expr(let.init);

    const bool saved = pattern_mut_;
    pattern_mut_ = let.is_mut;
    resolve_pattern(let.pattern);
    pattern_mut_ = saved;
}

}
