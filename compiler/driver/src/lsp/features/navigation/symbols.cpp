#include "lsp/features/navigation/symbols.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <variant>

#include "ast/expr.hpp"
#include "ast/pattern.hpp"
#include "ast/ty.hpp"
#include "interner.hpp"
#include "types/adt/adt.hpp"

namespace mosaic::lsp {

std::optional<std::uint32_t>
field_ordinal(const driver::Compilation& compilation, sema::DefId owner, std::uint32_t index) {
    const sema::AdtInfo* info = compilation.typed.adts.find(owner);
    if (info == nullptr || index < info->field_base) {
        return std::nullopt;
    }
    return index - info->field_base;
}

std::optional<SymbolTarget> member_field_target(
    const driver::Compilation& compilation,
    const UnitContext& context,
    const Node& node
) {
    if (node.kind != NodeKind::Expr || node.index >= context.types->members.size() ||
        node.index >= context.types->exprs.size()) {
        return std::nullopt;
    }

    const std::uint32_t member = context.types->members[node.index];
    if (member == sema::Resolution::none) {
        return std::nullopt;
    }

    const front::Expr& expr = context.ast->exprs[front::ExprId{node.index}];
    const auto* field = std::get_if<front::FieldExpr>(&expr.data);
    if (field == nullptr) {
        return std::nullopt;
    }

    const sema::TypeRef base =
        peel_references(compilation.typed.types, context.types->of(field->base));
    if (!base.valid() || compilation.typed.types.kind(base) != sema::TypeKind::Adt) {
        return std::nullopt;
    }

    const sema::DefId owner = compilation.typed.types.adt_def(base);
    const sema::AdtInfo* info = compilation.typed.adts.find(owner);
    if (info == nullptr || info->is_enum || member >= info->count) {
        return std::nullopt;
    }

    return SymbolTarget{
        .kind = SymbolKind::Field,
        .owner = owner.value,
        .field = member,
    };
}

std::optional<SymbolTarget> method_target(const UnitContext& context, const Node& node) {
    if (node.kind != NodeKind::Expr || node.index >= context.types->methods.size()) {
        return std::nullopt;
    }

    const sema::DefId def = context.types->methods[node.index];
    if (!def.valid()) {
        return std::nullopt;
    }

    const front::Expr& expr = context.ast->exprs[front::ExprId{node.index}];
    if (!std::holds_alternative<front::MethodCallExpr>(expr.data)) {
        return std::nullopt;
    }

    return SymbolTarget{.kind = SymbolKind::Def, .def = def};
}

namespace {

base::Span symbol_span(std::uint32_t offset, base::Symbol name, const base::Interner& interner) {
    if (offset == 0) {
        return {};
    }
    return base::Span{
        .start = offset,
        .end = offset + static_cast<std::uint32_t>(interner.resolve(name).size()),
    };
}

base::Span expr_name_span(const front::Expr& expr, const base::Interner& interner) {
    if (std::holds_alternative<front::NameExpr>(expr.data)) {
        return expr.span;
    }
    if (const auto* field = std::get_if<front::FieldExpr>(&expr.data)) {
        return symbol_span(field->name_offset, field->name, interner);
    }
    if (const auto* call = std::get_if<front::MethodCallExpr>(&expr.data)) {
        return symbol_span(call->name_offset, call->name, interner);
    }
    return {};
}

base::Span node_name_span(const front::Ast& ast, const Node& node, const base::Interner& interner) {
    switch (node.kind) {
    case NodeKind::Expr:
        return expr_name_span(ast.exprs[front::ExprId{node.index}], interner);
    case NodeKind::Pattern: {
        const front::Pattern& pattern = ast.patterns[front::PatternId{node.index}];
        if (const auto* binding = std::get_if<front::BindingPattern>(&pattern.data)) {
            return binding->name_span;
        }
        return {};
    }
    case NodeKind::Type: {
        const front::Type& type = ast.types[front::TypeId{node.index}];
        if (const auto* path = std::get_if<front::PathType>(&type.data)) {
            return ast.symbol_lists[path->segments].size() == 1 ? type.span : base::Span{};
        }
        return {};
    }
    }
    return {};
}

bool contains(base::Span span, std::uint32_t offset) {
    return !span.empty() && offset >= span.start && offset < span.end;
}

std::optional<SymbolTarget> literal_field_target(
    const driver::Compilation& compilation,
    const UnitContext& context,
    const Node& node,
    std::uint32_t offset
) {
    if (node.kind != NodeKind::Expr) {
        return std::nullopt;
    }

    const front::Expr& expr = context.ast->exprs[front::ExprId{node.index}];
    const auto* literal = std::get_if<front::StructLiteralExpr>(&expr.data);
    if (literal == nullptr || !literal->path.valid()) {
        return std::nullopt;
    }

    const sema::Resolution& path = context.resolution->of(literal->path);
    if (path.kind != sema::ResKind::Item && path.kind != sema::ResKind::Builtin) {
        return std::nullopt;
    }

    const sema::DefId owner{path.id};
    const sema::AdtInfo* info = compilation.typed.adts.find(owner);
    if (info == nullptr) {
        return std::nullopt;
    }

    const std::span<const sema::Payload> fields =
        std::span<const sema::Payload>(compilation.typed.adts.payloads)
            .subspan(info->first, info->count);
    for (const front::FieldInit& init : context.ast->field_inits[literal->fields]) {
        if (!contains(init.name_span, offset)) {
            continue;
        }
        for (std::size_t i = 0; i < fields.size(); ++i) {
            if (fields[i].name == init.name) {
                return SymbolTarget{
                    .kind = SymbolKind::Field,
                    .owner = owner.value,
                    .field = static_cast<std::uint32_t>(i),
                };
            }
        }
    }
    return std::nullopt;
}

}

std::optional<Node> find_node(const front::Ast& ast, std::uint32_t offset) {
    std::optional<Node> best;

    const auto consider = [&best, offset](NodeKind kind, std::uint32_t index, base::Span span) {
        if (span.empty() || offset < span.start || offset >= span.end) {
            return;
        }
        if (!best || span.length() < best->span.length()) {
            best = Node{.kind = kind, .index = index, .span = span};
        }
    };

    for (std::size_t i = 0; i < ast.exprs.size(); ++i) {
        consider(
            NodeKind::Expr,
            static_cast<std::uint32_t>(i),
            ast.exprs[front::ExprId{static_cast<std::uint32_t>(i)}].span
        );
    }
    for (std::size_t i = 0; i < ast.patterns.size(); ++i) {
        consider(
            NodeKind::Pattern,
            static_cast<std::uint32_t>(i),
            ast.patterns[front::PatternId{static_cast<std::uint32_t>(i)}].span
        );
    }
    for (std::size_t i = 0; i < ast.types.size(); ++i) {
        consider(
            NodeKind::Type,
            static_cast<std::uint32_t>(i),
            ast.types[front::TypeId{static_cast<std::uint32_t>(i)}].span
        );
    }

    return best;
}

const sema::Resolution& resolution_of(const UnitContext& context, const Node& node) {
    switch (node.kind) {
    case NodeKind::Expr:
        return context.resolution->exprs[node.index];
    case NodeKind::Pattern:
        return context.resolution->patterns[node.index];
    case NodeKind::Type:
        return context.resolution->types[node.index];
    }
    return context.resolution->exprs[node.index];
}

std::optional<SymbolTarget> symbol_at(
    const driver::Compilation& compilation,
    const UnitContext& context,
    const Node& node,
    std::uint32_t offset
) {
    if (const std::optional<SymbolTarget> literal =
            literal_field_target(compilation, context, node, offset)) {
        return literal;
    }

    if (!contains(node_name_span(*context.ast, node, compilation.interner), offset)) {
        return std::nullopt;
    }

    const sema::Resolution& resolution = resolution_of(context, node);
    switch (resolution.kind) {
    case sema::ResKind::Local: {
        const std::optional<std::uint32_t> index = local_index(context, node.span, resolution);
        if (!index) {
            return std::nullopt;
        }
        return SymbolTarget{
            .kind = SymbolKind::Local,
            .unit = context.unit,
            .local = *index,
        };
    }
    case sema::ResKind::Item:
    case sema::ResKind::Builtin:
        return SymbolTarget{
            .kind = SymbolKind::Def,
            .def = sema::DefId{resolution.id},
        };
    case sema::ResKind::Field: {
        if (resolution.aux == sema::Resolution::none) {
            return std::nullopt;
        }
        const std::optional<std::uint32_t> ordinal =
            field_ordinal(compilation, sema::DefId{resolution.aux}, resolution.id);
        if (!ordinal) {
            return std::nullopt;
        }
        return SymbolTarget{
            .kind = SymbolKind::Field,
            .owner = resolution.aux,
            .field = *ordinal,
        };
    }
    case sema::ResKind::Unresolved:
        if (const std::optional<SymbolTarget> method = method_target(context, node)) {
            return method;
        }
        return member_field_target(compilation, context, node);
    default:
        return std::nullopt;
    }
}

}
