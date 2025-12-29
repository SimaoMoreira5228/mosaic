#pragma once

#include <variant>

#include "ast/ids.hpp"
#include "ast/item.hpp"
#include "span.hpp"

namespace mosaic::front {

struct LetStmt {
    PatternId pattern;
    TypeId type;
    ExprId init;
    List<Attr> attrs;
    bool is_mut = false;
};

struct DeferStmt {
    ExprId body;
    bool on_error = false;
};

struct ExprStmt {
    ExprId expr;
};

struct ItemStmt {
    ItemId item;
};

using StmtData = std::variant<LetStmt, DeferStmt, ExprStmt, ItemStmt>;

struct Stmt {
    base::Span span;
    StmtData data;
};

}
