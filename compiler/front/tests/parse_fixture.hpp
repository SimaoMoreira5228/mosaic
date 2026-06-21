#pragma once

#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "ast/ast.hpp"
#include "ast/dump/dump.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "parser/parser.hpp"

namespace mosaic::front {

struct Parsed {
    std::string text;
    base::Interner interner;
    base::Diagnostics diagnostics;
    Ast ast;

    [[nodiscard]] std::string dump_all() const {
        return dump(ast, interner);
    }

    [[nodiscard]] std::vector<std::string> codes() const {
        std::vector<std::string> result;
        for (const base::Diagnostic& diagnostic : diagnostics.all()) {
            result.emplace_back(diagnostic.code);
        }
        return result;
    }

    [[nodiscard]] bool ok() const {
        return !diagnostics.has_errors();
    }

    [[nodiscard]] const FnItem& first_fn() const {
        const ItemId id = ast.item_lists[ast.module.items][0];
        return std::get<FnItem>(ast.items[id].data);
    }

    [[nodiscard]] const BlockExpr& first_body() const {
        return std::get<BlockExpr>(ast.exprs[first_fn().body].data);
    }
};

inline Parsed parse_source(std::string text) {
    Parsed parsed;
    parsed.text = std::move(text);
    parsed.ast = parse(base::FileId{0}, parsed.text, parsed.interner, parsed.diagnostics);
    return parsed;
}

inline std::string expr_dump(std::string_view expr) {
    const Parsed parsed = parse_source("fn t() { " + std::string(expr) + " }");
    if (!parsed.ok()) {
        return "ERROR " + parsed.codes().front();
    }

    const BlockExpr& body = parsed.first_body();
    if (body.tail.valid()) {
        return dump_expr(parsed.ast, parsed.interner, body.tail);
    }

    const StmtId last = parsed.ast.stmt_lists[body.statements].back();
    const auto& stmt = std::get<ExprStmt>(parsed.ast.stmts[last].data);
    return dump_expr(parsed.ast, parsed.interner, stmt.expr);
}

inline std::string block_dump(std::string_view statements) {
    const Parsed parsed = parse_source("fn t() { " + std::string(statements) + " }");
    if (!parsed.ok()) {
        return "ERROR " + parsed.codes().front();
    }
    return dump_expr(parsed.ast, parsed.interner, parsed.first_fn().body);
}

inline std::string type_dump(std::string_view type) {
    const Parsed parsed = parse_source("fn t() { let x: " + std::string(type) + " = 0; }");
    if (!parsed.ok()) {
        return "ERROR " + parsed.codes().front();
    }

    const StmtId first = parsed.ast.stmt_lists[parsed.first_body().statements][0];
    const auto& let = std::get<LetStmt>(parsed.ast.stmts[first].data);
    return dump_type(parsed.ast, parsed.interner, let.type);
}

inline std::string pattern_dump(std::string_view pattern) {
    const Parsed parsed = parse_source("fn t() { let " + std::string(pattern) + " = 0; }");
    if (!parsed.ok()) {
        return "ERROR " + parsed.codes().front();
    }

    const StmtId first = parsed.ast.stmt_lists[parsed.first_body().statements][0];
    const auto& let = std::get<LetStmt>(parsed.ast.stmts[first].data);
    return dump_pattern(parsed.ast, parsed.interner, let.pattern);
}

inline std::string item_dump(std::string_view source) {
    const Parsed parsed = parse_source(std::string(source));
    if (!parsed.ok()) {
        return "ERROR " + parsed.codes().front();
    }
    return parsed.dump_all();
}

}
