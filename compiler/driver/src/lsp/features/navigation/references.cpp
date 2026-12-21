#include "lsp/features/navigation/references.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "ast/expr.hpp"
#include "ast/pattern.hpp"
#include "ast/ty.hpp"
#include "lexer/token.hpp"
#include "lsp/analysis/semantic.hpp"
#include "lsp/features/navigation/symbols.hpp"
#include "lsp/protocol/uri.hpp"
#include "package/package.hpp"

namespace mosaic::lsp {

namespace {

struct Occurrence {
    base::FileId file;
    base::Span span;
    bool declaration = false;
};

struct Occurrences {
    std::vector<Occurrence> items;
    bool complete = true;
};

base::Span expr_name_span(const front::Expr& expr, const base::Interner& interner) {
    if (std::holds_alternative<front::NameExpr>(expr.data)) {
        return expr.span;
    }
    if (const auto* field = std::get_if<front::FieldExpr>(&expr.data)) {
        if (field->name_offset == 0) {
            return {};
        }
        return base::Span{
            .start = field->name_offset,
            .end = field->name_offset +
                static_cast<std::uint32_t>(interner.resolve(field->name).size()),
        };
    }
    if (const auto* call = std::get_if<front::MethodCallExpr>(&expr.data)) {
        if (call->name_offset == 0) {
            return {};
        }
        return base::Span{
            .start = call->name_offset,
            .end =
                call->name_offset + static_cast<std::uint32_t>(interner.resolve(call->name).size()),
        };
    }
    return {};
}

bool is_item_resolution(const sema::Resolution& resolution) {
    return resolution.kind == sema::ResKind::Item || resolution.kind == sema::ResKind::Builtin;
}

std::optional<sema::DefId>
literal_owner(const UnitContext& context, const front::StructLiteralExpr& literal) {
    if (!literal.path.valid()) {
        return std::nullopt;
    }
    const sema::Resolution& path = context.resolution->of(literal.path);
    if (!is_item_resolution(path)) {
        return std::nullopt;
    }
    return sema::DefId{path.id};
}

std::optional<std::uint32_t>
field_by_name(const driver::Compilation& compilation, sema::DefId owner, base::Symbol name) {
    const sema::AdtInfo* info = compilation.typed.adts.find(owner);
    if (info == nullptr) {
        return std::nullopt;
    }

    const std::span<const sema::Payload> fields =
        std::span<const sema::Payload>(compilation.typed.adts.payloads)
            .subspan(info->first, info->count);
    for (std::size_t i = 0; i < fields.size(); ++i) {
        if (fields[i].name == name) {
            return static_cast<std::uint32_t>(i);
        }
    }
    return std::nullopt;
}

std::optional<UnitContext>
unit_context(const driver::Compilation& compilation, std::uint32_t unit) {
    const sema::Package& package = compilation.resolved.package;
    if (unit >= package.units.size() || unit >= compilation.resolved.units.size() ||
        unit >= compilation.typed.units.size()) {
        return std::nullopt;
    }

    return UnitContext{
        .unit = unit,
        .ast = package.units[unit].ast,
        .resolution = &compilation.resolved.units[unit],
        .types = &compilation.typed.units[unit],
        .file = package.units[unit].file,
    };
}

void add_occurrence(
    Occurrences& out,
    base::FileId file,
    base::Span span,
    bool declaration,
    bool matched
) {
    if (!matched) {
        return;
    }
    if (span.empty()) {
        out.complete = false;
        return;
    }
    out.items.push_back(Occurrence{.file = file, .span = span, .declaration = declaration});
}

bool matches(const SymbolTarget& target, const sema::Resolution& resolution) {
    switch (target.kind) {
    case SymbolKind::Local:
        return resolution.kind == sema::ResKind::Local;
    case SymbolKind::Def:
        return is_item_resolution(resolution) && sema::DefId{resolution.id} == target.def;
    case SymbolKind::Field:
        return resolution.kind == sema::ResKind::Field && resolution.aux == target.owner &&
            resolution.id == target.field;
    }
    return false;
}

void collect_expressions(
    const driver::Compilation& compilation,
    const UnitContext& context,
    const SymbolTarget& target,
    Occurrences& out
) {
    const front::Ast& ast = *context.ast;
    const sema::UnitResolution& resolution = *context.resolution;

    for (std::size_t i = 0; i < ast.exprs.size(); ++i) {
        const auto index = static_cast<std::uint32_t>(i);
        const front::Expr& expr = ast.exprs[front::ExprId{index}];
        const sema::Resolution& found = resolution.exprs[index];

        if (target.kind == SymbolKind::Field) {
            bool matched = false;
            if (found.kind == sema::ResKind::Field && found.aux == target.owner) {
                const std::optional<std::uint32_t> ordinal =
                    field_ordinal(compilation, sema::DefId{target.owner}, found.id);
                matched = ordinal == target.field;
            } else if (found.kind == sema::ResKind::Unresolved) {
                const Node node{.kind = NodeKind::Expr, .index = index, .span = expr.span};
                const std::optional<SymbolTarget> member =
                    member_field_target(compilation, context, node);
                matched = member.has_value() && member->owner == target.owner &&
                    member->field == target.field;
            }
            add_occurrence(
                out,
                context.file,
                expr_name_span(expr, compilation.interner),
                false,
                matched
            );
            continue;
        }

        if (target.kind == SymbolKind::Def && found.kind == sema::ResKind::Unresolved) {
            const Node node{.kind = NodeKind::Expr, .index = index, .span = expr.span};
            const std::optional<SymbolTarget> method = method_target(context, node);
            if (method) {
                add_occurrence(
                    out,
                    context.file,
                    expr_name_span(expr, compilation.interner),
                    false,
                    method->def == target.def
                );
                continue;
            }
        }

        if (!matches(target, found)) {
            continue;
        }

        bool same_local = true;
        if (target.kind == SymbolKind::Local) {
            const std::optional<std::uint32_t> local = local_index(context, expr.span, found);
            same_local = local.has_value() && *local == target.local;
        }

        add_occurrence(
            out,
            context.file,
            expr_name_span(expr, compilation.interner),
            false,
            same_local
        );
    }

    if (target.kind == SymbolKind::Field) {
        for (std::size_t i = 0; i < ast.exprs.size(); ++i) {
            const front::Expr& expr = ast.exprs[front::ExprId{static_cast<std::uint32_t>(i)}];
            const auto* literal = std::get_if<front::StructLiteralExpr>(&expr.data);
            if (literal == nullptr) {
                continue;
            }
            const std::optional<sema::DefId> owner = literal_owner(context, *literal);
            if (!owner || owner->value != target.owner) {
                continue;
            }

            const std::span<const front::FieldInit> inits = ast.field_inits[literal->fields];
            for (const front::FieldInit& init : inits) {
                const std::optional<std::uint32_t> ordinal =
                    field_by_name(compilation, *owner, init.name);
                if (ordinal != target.field) {
                    continue;
                }
                if (!init.value.valid()) {
                    out.complete = false;
                }
                add_occurrence(out, context.file, init.name_span, false, true);
            }
        }
        return;
    }

    if (target.kind != SymbolKind::Local) {
        return;
    }

    for (std::size_t i = 0; i < ast.exprs.size(); ++i) {
        const front::Expr& expr = ast.exprs[front::ExprId{static_cast<std::uint32_t>(i)}];
        const auto* literal = std::get_if<front::StructLiteralExpr>(&expr.data);
        if (literal == nullptr) {
            continue;
        }

        const std::span<const front::FieldInit> inits = ast.field_inits[literal->fields];
        for (std::size_t j = 0; j < inits.size(); ++j) {
            const std::uint32_t index = literal->fields.start + static_cast<std::uint32_t>(j);
            const sema::Resolution& found = resolution.field_inits[index];
            if (found.kind != sema::ResKind::Local) {
                continue;
            }
            const std::optional<std::uint32_t> local = local_index(context, inits[j].span, found);
            add_occurrence(
                out,
                context.file,
                inits[j].name_span,
                false,
                local.has_value() && *local == target.local
            );
        }
    }
}

void collect_types(const UnitContext& context, const SymbolTarget& target, Occurrences& out) {
    if (target.kind != SymbolKind::Def) {
        return;
    }

    const front::Ast& ast = *context.ast;
    const sema::UnitResolution& resolution = *context.resolution;

    for (std::size_t i = 0; i < ast.types.size(); ++i) {
        const auto index = static_cast<std::uint32_t>(i);
        const sema::Resolution& found = resolution.types[index];
        if (!matches(target, found)) {
            continue;
        }

        const front::Type& type = ast.types[front::TypeId{index}];
        const auto* path = std::get_if<front::PathType>(&type.data);
        const bool single = path != nullptr && ast.symbol_lists[path->segments].size() == 1;
        add_occurrence(out, context.file, single ? type.span : base::Span{}, false, true);
    }
}

void collect_patterns(const UnitContext& context, const SymbolTarget& target, Occurrences& out) {
    if (target.kind != SymbolKind::Def) {
        return;
    }

    const front::Ast& ast = *context.ast;
    const sema::UnitResolution& resolution = *context.resolution;

    for (std::size_t i = 0; i < ast.patterns.size(); ++i) {
        const auto index = static_cast<std::uint32_t>(i);
        const front::Pattern& pattern = ast.patterns[front::PatternId{index}];
        if (!matches(target, resolution.patterns[index])) {
            continue;
        }

        base::Span span;
        if (const auto* binding = std::get_if<front::BindingPattern>(&pattern.data)) {
            span = binding->name_span;
        }
        add_occurrence(out, context.file, span, false, true);
    }
}

void collect_declaration(
    const driver::Compilation& compilation,
    const SymbolTarget& target,
    Occurrences& out
) {
    const sema::Package& package = compilation.resolved.package;

    if (target.kind == SymbolKind::Def) {
        if (!target.def.valid() || target.def.value >= package.defs.size()) {
            out.complete = false;
            return;
        }
        const sema::Def& def = package.defs[target.def];
        if (def.unit >= package.units.size()) {
            out.complete = false;
            return;
        }
        add_occurrence(out, package.units[def.unit].file, def.name_span, true, true);
        return;
    }

    if (target.kind == SymbolKind::Local) {
        if (target.unit >= compilation.resolved.units.size()) {
            out.complete = false;
            return;
        }
        const sema::UnitResolution& resolution = compilation.resolved.units[target.unit];
        if (target.local >= resolution.locals.size() || target.unit >= package.units.size()) {
            out.complete = false;
            return;
        }
        add_occurrence(
            out,
            package.units[target.unit].file,
            resolution.locals[target.local].name_span,
            true,
            true
        );
        return;
    }

    for (const sema::AdtInfo& info : compilation.typed.adts.all()) {
        if (info.def.value != target.owner || target.field >= info.count) {
            continue;
        }
        const std::span<const sema::Payload> fields =
            std::span<const sema::Payload>(compilation.typed.adts.payloads)
                .subspan(info.first, info.count);
        const sema::Payload& payload = fields[target.field];
        if (info.unit >= package.units.size()) {
            out.complete = false;
            return;
        }
        add_occurrence(out, package.units[info.unit].file, payload.name_span, true, true);
        return;
    }

    out.complete = false;
}

Occurrences collect(const driver::Compilation& compilation, const SymbolTarget& target) {
    Occurrences out;

    const sema::Package& package = compilation.resolved.package;
    for (std::uint32_t unit = 0; unit < package.units.size(); ++unit) {
        const std::optional<UnitContext> context = unit_context(compilation, unit);
        if (!context) {
            continue;
        }
        collect_expressions(compilation, *context, target, out);
        collect_types(*context, target, out);
        collect_patterns(*context, target, out);
    }

    collect_declaration(compilation, target, out);

    std::sort(
        out.items.begin(),
        out.items.end(),
        [](const Occurrence& left, const Occurrence& right) {
            if (left.file.value != right.file.value) {
                return left.file.value < right.file.value;
            }
            if (left.span.start != right.span.start) {
                return left.span.start < right.span.start;
            }
            return left.span.end < right.span.end;
        }
    );
    out.items.erase(
        std::unique(
            out.items.begin(),
            out.items.end(),
            [](const Occurrence& left, const Occurrence& right) {
                return left.file.value == right.file.value && left.span.start == right.span.start &&
                    left.span.end == right.span.end;
            }
        ),
        out.items.end()
    );
    return out;
}

std::vector<base::Span> assignment_targets(const front::Ast& ast, const base::Interner& interner) {
    std::vector<base::Span> spans;
    for (std::size_t i = 0; i < ast.exprs.size(); ++i) {
        const front::Expr& expr = ast.exprs[front::ExprId{static_cast<std::uint32_t>(i)}];
        const auto* binary = std::get_if<front::BinaryExpr>(&expr.data);
        if (binary == nullptr || binary->op < front::BinaryOp::Assign || !binary->lhs.valid()) {
            continue;
        }
        const base::Span span = expr_name_span(ast.exprs[binary->lhs], interner);
        if (!span.empty()) {
            spans.push_back(span);
        }
    }
    return spans;
}

bool assigns_to(std::span<const base::Span> targets, base::Span span) {
    return std::ranges::any_of(targets, [span](const base::Span& target) {
        return target == span;
    });
}

std::optional<SymbolTarget> target_at(
    const driver::Compilation& compilation,
    std::string_view document_uri,
    Position position
) {
    const std::optional<UnitContext> context = find_unit(compilation, document_uri);
    if (!context) {
        return std::nullopt;
    }

    const base::SourceFile& file = compilation.sources.file(context->file);
    const std::uint32_t offset = offset_at(file, position);
    const std::optional<Node> node = find_node(*context->ast, offset);
    if (!node) {
        return std::nullopt;
    }
    return symbol_at(compilation, *context, *node, offset);
}

bool valid_identifier(std::string_view name) {
    if (name.empty() || front::keyword_kind(name)) {
        return false;
    }

    const auto is_letter = [](char value) {
        return (value >= 'a' && value <= 'z') || (value >= 'A' && value <= 'Z') || value == '_';
    };
    const auto is_digit = [](char value) {
        return value >= '0' && value <= '9';
    };

    if (!is_letter(name.front())) {
        return false;
    }
    for (const char value : name) {
        if (!is_letter(value) && !is_digit(value)) {
            return false;
        }
    }
    return true;
}

bool item_has_export(
    const driver::Compilation& compilation,
    const front::Ast& ast,
    const sema::Def& def
) {
    if (!def.item.valid() || def.item.value >= ast.items.size()) {
        return false;
    }
    const front::Item& item = ast.items[def.item];
    for (const front::Attr& attr : ast.attrs[item.attrs]) {
        if (front::unqualified_attr(ast, attr) &&
            compilation.interner.resolve(attr.name) == "export") {
            return true;
        }
    }
    return false;
}

bool exported(const driver::Compilation& compilation, const SymbolTarget& target) {
    if (target.kind != SymbolKind::Def) {
        return false;
    }

    const sema::Package& package = compilation.resolved.package;
    if (!target.def.valid() || target.def.value >= package.defs.size()) {
        return false;
    }

    sema::DefId current = target.def;
    for (std::size_t step = 0; step < 8 && current.valid() && current.value < package.defs.size();
         ++step) {
        const sema::Def& def = package.defs[current];
        if (def.unit < package.units.size() &&
            item_has_export(compilation, package.ast(def.unit), def)) {
            return true;
        }
        current = def.parent;
    }
    return false;
}

}

std::vector<Location> references(
    const driver::Compilation& compilation,
    std::string_view document_uri,
    Position position,
    bool include_declaration
) {
    const std::optional<SymbolTarget> target = target_at(compilation, document_uri, position);
    if (!target) {
        return {};
    }

    const Occurrences found = collect(compilation, *target);
    std::vector<Location> locations;
    locations.reserve(found.items.size());
    for (const Occurrence& occurrence : found.items) {
        if (occurrence.declaration && !include_declaration) {
            continue;
        }
        const base::SourceFile& file = compilation.sources.file(occurrence.file);
        locations.push_back(
            Location{
                .uri = path_to_uri(file.path()),
                .range = range_of(file, occurrence.span),
            }
        );
    }
    return locations;
}

std::vector<DocumentHighlight> highlights(
    const driver::Compilation& compilation,
    std::string_view document_uri,
    Position position
) {
    const std::optional<UnitContext> context = find_unit(compilation, document_uri);
    if (!context) {
        return {};
    }

    const std::optional<SymbolTarget> target = target_at(compilation, document_uri, position);
    if (!target) {
        return {};
    }

    const Occurrences found = collect(compilation, *target);

    std::vector<base::Span> writes;
    if (target->kind == SymbolKind::Local) {
        writes = assignment_targets(*context->ast, compilation.interner);
    }

    const base::SourceFile& file = compilation.sources.file(context->file);
    std::vector<DocumentHighlight> result;
    result.reserve(found.items.size());
    for (const Occurrence& occurrence : found.items) {
        if (occurrence.file != context->file) {
            continue;
        }

        std::int64_t kind = 1;
        if (target->kind == SymbolKind::Local) {
            kind = occurrence.declaration || assigns_to(writes, occurrence.span) ? 3 : 2;
        }

        result.push_back(
            DocumentHighlight{
                .range = range_of(file, occurrence.span),
                .kind = kind,
            }
        );
    }
    return result;
}

std::optional<WorkspaceEdit> rename(
    const driver::Compilation& compilation,
    std::string_view document_uri,
    Position position,
    std::string_view new_name
) {
    if (!valid_identifier(new_name)) {
        return std::nullopt;
    }

    const std::optional<SymbolTarget> target = target_at(compilation, document_uri, position);
    if (!target || exported(compilation, *target)) {
        return std::nullopt;
    }

    const Occurrences found = collect(compilation, *target);
    const bool has_declaration = std::ranges::any_of(found.items, [](const Occurrence& item) {
        return item.declaration;
    });
    if (!found.complete || !has_declaration) {
        return std::nullopt;
    }

    WorkspaceEdit edit;
    for (const Occurrence& occurrence : found.items) {
        const base::SourceFile& file = compilation.sources.file(occurrence.file);
        const std::string uri = path_to_uri(file.path());
        if (edit.documents.empty() || edit.documents.back().uri != uri) {
            edit.documents.push_back(TextDocumentEdit{.uri = uri, .edits = {}});
        }
        edit.documents.back().edits.push_back(
            TextEdit{
                .range = range_of(file, occurrence.span),
                .new_text = std::string(new_name),
            }
        );
    }

    if (edit.documents.empty()) {
        return std::nullopt;
    }
    return edit;
}

}
