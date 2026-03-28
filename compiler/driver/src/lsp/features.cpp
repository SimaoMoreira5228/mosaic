#include "lsp/features.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

#include "ast/ast.hpp"
#include "def/def.hpp"
#include "lsp/semantic.hpp"
#include "lsp/uri.hpp"
#include "package/package.hpp"
#include "resolve/resolution.hpp"
#include "types/adt.hpp"

namespace mosaic::lsp {

namespace {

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

std::optional<std::string> hover_local(
    const driver::Compilation& compilation,
    const UnitContext& context,
    const Node& node,
    const sema::Resolution& resolution
) {
    const std::optional<std::uint32_t> index = local_index(context, node.span, resolution);
    if (!index || *index >= context.resolution->locals.size() ||
        *index >= context.types->locals.size()) {
        return std::nullopt;
    }

    const sema::LocalDef& local = context.resolution->locals[*index];
    const sema::TypeRef type = context.types->locals[*index];

    std::string text;
    if (local.kind == sema::LocalKind::Binding) {
        text += local.is_mut ? "var " : "let ";
    }
    text += compilation.interner.resolve(local.name);
    text += ": ";
    text += show_type(compilation, type);
    return text;
}

struct FieldInfo {
    base::Span span;
    sema::TypeRef type;
    std::string name;
};

std::optional<FieldInfo> field_info(
    const driver::Compilation& compilation,
    const UnitContext& context,
    const Node& node,
    const sema::Resolution& resolution
) {
    sema::TypeRef shown;
    if (node.kind == NodeKind::Expr) {
        shown = context.types->of(front::ExprId{node.index});
    }

    if (resolution.kind == sema::ResKind::Field && resolution.aux != sema::Resolution::none) {
        const sema::AdtInfo* info = compilation.typed.adts.find(sema::DefId{resolution.aux});
        if (info == nullptr || info->field_base > resolution.id) {
            return std::nullopt;
        }

        const std::span<const sema::Payload> fields = compilation.typed.adts.fields(*info);
        const std::uint32_t index = resolution.id - info->field_base;
        if (index >= fields.size()) {
            return std::nullopt;
        }

        return FieldInfo{
            .span = fields[index].span,
            .type = shown,
            .name = std::string(compilation.interner.resolve(fields[index].name)),
        };
    }

    if (node.kind != NodeKind::Expr) {
        return std::nullopt;
    }

    const front::Expr& expr = context.ast->exprs[front::ExprId{node.index}];
    const auto* field = std::get_if<front::FieldExpr>(&expr.data);
    if (field == nullptr) {
        return std::nullopt;
    }

    const std::uint32_t member = context.types->members[node.index];
    if (member == sema::Resolution::none) {
        return std::nullopt;
    }

    const sema::TypeRef base =
        peel_references(compilation.typed.types, context.types->of(field->base));
    if (!base.valid() || compilation.typed.types.kind(base) != sema::TypeKind::Adt) {
        return std::nullopt;
    }

    const sema::AdtInfo* info = compilation.typed.adts.find(compilation.typed.types.adt_def(base));
    if (info == nullptr || info->is_enum) {
        return std::nullopt;
    }

    const std::span<const sema::Payload> fields = compilation.typed.adts.fields(*info);
    if (member >= fields.size()) {
        return std::nullopt;
    }

    return FieldInfo{
        .span = fields[member].span,
        .type = shown,
        .name = std::string(compilation.interner.resolve(field->name)),
    };
}

std::optional<std::string> hover_field(
    const driver::Compilation& compilation,
    const UnitContext& context,
    const Node& node,
    const sema::Resolution& resolution
) {
    const std::optional<FieldInfo> field = field_info(compilation, context, node, resolution);
    if (!field) {
        return std::nullopt;
    }

    std::string text = "field ";
    text += field->name;
    text += ": ";
    text += show_type(compilation, field->type);
    return text;
}

std::optional<std::string>
hover_node(const driver::Compilation& compilation, const UnitContext& context, const Node& node) {
    const sema::Resolution& resolution = resolution_of(context, node);

    if (resolution.kind == sema::ResKind::Local) {
        return hover_local(compilation, context, node, resolution);
    }
    if (resolution.kind == sema::ResKind::Field) {
        return hover_field(compilation, context, node, resolution);
    }
    if (resolution.kind == sema::ResKind::Item || resolution.kind == sema::ResKind::Builtin) {
        return describe_def(compilation, sema::DefId{resolution.id});
    }
    if (resolution.kind == sema::ResKind::SelfType) {
        return std::string("Self");
    }
    if (resolution.kind == sema::ResKind::GenericParam) {
        return std::string("generic parameter");
    }

    if (node.kind == NodeKind::Expr) {
        const front::Expr& expr = context.ast->exprs[front::ExprId{node.index}];
        if (std::holds_alternative<front::FieldExpr>(expr.data)) {
            return hover_field(compilation, context, node, resolution);
        }
    }
    return std::nullopt;
}

std::optional<Definition>
definition_at_file(const driver::Compilation& compilation, base::FileId file, base::Span span) {
    if (span.empty()) {
        return std::nullopt;
    }

    return Definition{
        .uri = path_to_uri(compilation.sources.file(file).path()),
        .range = range_of(compilation.sources.file(file), span),
    };
}

std::optional<Definition>
definition_of_def(const driver::Compilation& compilation, sema::DefId def_id) {
    const sema::Package& package = compilation.resolved.package;
    if (!def_id.valid() || def_id.value >= package.defs.size()) {
        return std::nullopt;
    }

    const sema::Def& def = package.defs[def_id];
    if (def.unit >= package.units.size()) {
        return std::nullopt;
    }

    return definition_at_file(compilation, package.units[def.unit].file, def.span);
}

std::optional<Definition> definition_of_field(
    const driver::Compilation& compilation,
    const UnitContext& context,
    const Node& node,
    const sema::Resolution& resolution
) {
    const std::optional<FieldInfo> field = field_info(compilation, context, node, resolution);
    if (!field || field->span.empty()) {
        return std::nullopt;
    }

    if (resolution.kind == sema::ResKind::Field && resolution.aux != sema::Resolution::none) {
        if (resolution.aux >= compilation.resolved.package.defs.size()) {
            return std::nullopt;
        }
        const sema::Def& owner = compilation.resolved.package.defs[sema::DefId{resolution.aux}];
        if (owner.unit < compilation.resolved.package.units.size()) {
            return definition_at_file(
                compilation,
                compilation.resolved.package.units[owner.unit].file,
                field->span
            );
        }
    }

    if (node.kind != NodeKind::Expr) {
        return std::nullopt;
    }

    const front::Expr& expr = context.ast->exprs[front::ExprId{node.index}];
    const auto* field_expr = std::get_if<front::FieldExpr>(&expr.data);
    if (field_expr == nullptr) {
        return std::nullopt;
    }

    const sema::TypeRef base =
        peel_references(compilation.typed.types, context.types->of(field_expr->base));
    if (!base.valid() || compilation.typed.types.kind(base) != sema::TypeKind::Adt) {
        return std::nullopt;
    }

    const sema::AdtInfo* info = compilation.typed.adts.find(compilation.typed.types.adt_def(base));
    if (info == nullptr || info->is_enum) {
        return std::nullopt;
    }
    if (info->def.value >= compilation.resolved.package.defs.size()) {
        return std::nullopt;
    }

    const sema::Def& owner = compilation.resolved.package.defs[info->def];
    if (owner.unit >= compilation.resolved.package.units.size()) {
        return std::nullopt;
    }

    return definition_at_file(
        compilation,
        compilation.resolved.package.units[owner.unit].file,
        field->span
    );
}

std::optional<Definition> definition_node(
    const driver::Compilation& compilation,
    const UnitContext& context,
    const Node& node
) {
    const sema::Resolution& resolution = resolution_of(context, node);

    if (resolution.kind == sema::ResKind::Local) {
        const std::optional<std::uint32_t> index = local_index(context, node.span, resolution);
        if (!index || *index >= context.resolution->locals.size()) {
            return std::nullopt;
        }
        return definition_at_file(
            compilation,
            context.file,
            context.resolution->locals[*index].span
        );
    }
    if (resolution.kind == sema::ResKind::Field) {
        return definition_of_field(compilation, context, node, resolution);
    }
    if (resolution.kind == sema::ResKind::Item || resolution.kind == sema::ResKind::Builtin) {
        return definition_of_def(compilation, sema::DefId{resolution.id});
    }

    if (node.kind == NodeKind::Expr) {
        const front::Expr& expr = context.ast->exprs[front::ExprId{node.index}];
        if (std::holds_alternative<front::FieldExpr>(expr.data)) {
            return definition_of_field(compilation, context, node, resolution);
        }
    }
    return std::nullopt;
}

}

std::optional<Hover>
hover(const driver::Compilation& compilation, std::string_view document_uri, Position position) {
    const std::optional<UnitContext> context = find_unit(compilation, document_uri);
    if (!context) {
        return std::nullopt;
    }

    const base::SourceFile& file = compilation.sources.file(context->file);
    const std::optional<Node> node = find_node(*context->ast, offset_at(file, position));
    if (!node) {
        return std::nullopt;
    }

    const std::optional<std::string> code = hover_node(compilation, *context, *node);
    if (!code) {
        return std::nullopt;
    }

    return Hover{
        .code = *code,
        .range = range_of(file, node->span),
    };
}

std::optional<Definition> definition(
    const driver::Compilation& compilation,
    std::string_view document_uri,
    Position position
) {
    const std::optional<UnitContext> context = find_unit(compilation, document_uri);
    if (!context) {
        return std::nullopt;
    }

    const base::SourceFile& file = compilation.sources.file(context->file);
    const std::optional<Node> node = find_node(*context->ast, offset_at(file, position));
    if (!node) {
        return std::nullopt;
    }

    return definition_node(compilation, *context, *node);
}

}
