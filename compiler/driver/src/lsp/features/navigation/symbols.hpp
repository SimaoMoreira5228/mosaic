#pragma once

#include <cstdint>
#include <optional>

#include "ast/ast.hpp"
#include "ids.hpp"
#include "lsp/analysis/semantic.hpp"
#include "resolve/resolution.hpp"
#include "run/pipeline.hpp"
#include "span.hpp"

namespace mosaic::lsp {

enum class NodeKind : std::uint8_t {
    Expr,
    Pattern,
    Type,
};

struct Node {
    NodeKind kind = NodeKind::Expr;
    std::uint32_t index = 0;
    base::Span span;
};

[[nodiscard]] std::optional<Node> find_node(const front::Ast& ast, std::uint32_t offset);

[[nodiscard]] const sema::Resolution& resolution_of(const UnitContext& context, const Node& node);

enum class SymbolKind : std::uint8_t {
    Local,
    Def,
    Field,
};

struct SymbolTarget {
    SymbolKind kind = SymbolKind::Def;
    std::uint32_t unit = 0;
    std::uint32_t local = 0;
    sema::DefId def = {};
    std::uint32_t owner = 0;
    std::uint32_t field = 0;
};

[[nodiscard]] std::optional<std::uint32_t>
field_ordinal(const driver::Compilation& compilation, sema::DefId owner, std::uint32_t index);

[[nodiscard]] std::optional<SymbolTarget> member_field_target(
    const driver::Compilation& compilation,
    const UnitContext& context,
    const Node& node
);

[[nodiscard]] std::optional<SymbolTarget>
method_target(const UnitContext& context, const Node& node);

[[nodiscard]] std::optional<SymbolTarget> symbol_at(
    const driver::Compilation& compilation,
    const UnitContext& context,
    const Node& node,
    std::uint32_t offset
);

}
