#pragma once

#include <cstddef>
#include <optional>

#include "ast/arena.hpp"
#include "ast/expr.hpp"
#include "ast/ids.hpp"
#include "ast/item.hpp"
#include "ast/pattern.hpp"
#include "ast/stmt.hpp"
#include "ast/ty.hpp"
#include "interner.hpp"
#include "span.hpp"

namespace mosaic::front {

struct Import {
    base::Span span;
    bool is_c = false;
    bool is_pub = false;
    List<base::Symbol> path;
    std::optional<base::Symbol> header;
    std::optional<base::Symbol> with_source;
    std::optional<base::Symbol> module;
    std::optional<base::Symbol> alias;
    std::optional<base::Symbol> strip_prefix;
};

struct Module {
    base::Span span;
    bool has_declaration = false;
    List<Attr> attrs;
    List<Attr> post_attrs;
    List<base::Symbol> path;
    List<Import> imports;
    List<ItemId> items;
};

struct Ast {
    Arena<ExprTag, Expr> exprs;
    Arena<StmtTag, Stmt> stmts;
    Arena<TypeTag, Type> types;
    Arena<PatternTag, Pattern> patterns;
    Arena<ItemTag, Item> items;

    ListPool<ExprId> expr_lists;
    ListPool<StmtId> stmt_lists;
    ListPool<TypeId> type_lists;
    ListPool<PatternId> pattern_lists;
    ListPool<ItemId> item_lists;
    ListPool<base::Symbol> symbol_lists;
    ListPool<Param> params;
    ListPool<GenericParam> generic_params;
    ListPool<Field> fields;
    ListPool<Variant> variants;
    ListPool<FieldInit> field_inits;
    ListPool<FieldPattern> field_patterns;
    ListPool<MatchArm> match_arms;
    ListPool<Attr> attrs;
    ListPool<Import> imports;

    BytePool strings;

    Module module;

    void reserve_for_tokens(std::size_t token_count);
};

[[nodiscard]] inline bool unqualified_attr(const Ast& ast, const Attr& attr) {
    return ast.symbol_lists[attr.path].size() <= 1;
}

}
