#include "lsp/features/editing/completion.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

#include "ast/ast.hpp"
#include "def/def.hpp"
#include "lsp/analysis/document_analysis.hpp"
#include "lsp/analysis/semantic.hpp"
#include "lsp/protocol/position.hpp"
#include "package/package.hpp"
#include "resolve/resolution.hpp"
#include "run/pipeline.hpp"
#include "source_map.hpp"
#include "types/adt/adt.hpp"
#include "types/core/typed.hpp"

namespace mosaic::lsp {

namespace {

constexpr std::string_view synthetic_member = "__mosaic_completion";

constexpr std::int64_t kind_method = 2;
constexpr std::int64_t kind_function = 3;
constexpr std::int64_t kind_field = 5;
constexpr std::int64_t kind_variable = 6;
constexpr std::int64_t kind_class = 7;
constexpr std::int64_t kind_interface = 8;
constexpr std::int64_t kind_module = 9;
constexpr std::int64_t kind_enum = 13;
constexpr std::int64_t kind_enum_member = 20;
constexpr std::int64_t kind_constant = 21;
constexpr std::int64_t kind_struct = 22;

void add_item(
    std::vector<CompletionItem>& items,
    std::unordered_set<std::string>& seen,
    std::string label,
    std::string detail,
    std::int64_t kind
) {
    if (label.empty() || !seen.insert(label).second) {
        return;
    }
    items.push_back(
        CompletionItem{
            .label = std::move(label),
            .detail = std::move(detail),
            .kind = kind,
        }
    );
}

std::int64_t kind_of_def(sema::DefKind kind) {
    switch (kind) {
    case sema::DefKind::Fn:
        return kind_function;
    case sema::DefKind::Method:
        return kind_method;
    case sema::DefKind::Struct:
        return kind_struct;
    case sema::DefKind::Enum:
        return kind_enum;
    case sema::DefKind::Variant:
        return kind_enum_member;
    case sema::DefKind::Interface:
        return kind_interface;
    case sema::DefKind::Const:
        return kind_constant;
    case sema::DefKind::TypeAlias:
    case sema::DefKind::Extend:
    case sema::DefKind::CNamespace:
    case sema::DefKind::Builtin:
        return kind_class;
    }
    return kind_variable;
}

void add_def_item(
    std::vector<CompletionItem>& items,
    std::unordered_set<std::string>& seen,
    const driver::Compilation& compilation,
    sema::DefId def_id
) {
    const sema::Package& package = compilation.resolved.package;
    if (!def_id.valid() || def_id.value >= package.defs.size()) {
        return;
    }

    const sema::Def& def = package.defs[def_id];
    add_item(
        items,
        seen,
        std::string(compilation.interner.resolve(def.name)),
        describe_def(compilation, def_id),
        kind_of_def(def.kind)
    );
}

void add_module_members(
    std::vector<CompletionItem>& items,
    std::unordered_set<std::string>& seen,
    const driver::Compilation& compilation,
    sema::ModuleId module,
    std::uint32_t from_unit
) {
    const sema::Package& package = compilation.resolved.package;
    const sema::Resolution base{.kind = sema::ResKind::Module, .id = module.value};
    std::vector<base::Symbol> names;
    package.member_names(base, names);

    std::ranges::sort(names, [&compilation](base::Symbol lhs, base::Symbol rhs) {
        return compilation.interner.resolve(lhs) < compilation.interner.resolve(rhs);
    });

    for (const base::Symbol name : names) {
        const sema::MemberLookup lookup =
            package.find_member(base, name, package.unit_modules[from_unit]);
        if (lookup.status != sema::MemberStatus::Found) {
            continue;
        }
        if (lookup.resolution.kind == sema::ResKind::Item ||
            lookup.resolution.kind == sema::ResKind::Builtin) {
            add_def_item(items, seen, compilation, sema::DefId{lookup.resolution.id});
        }
    }
}

void add_type_members(
    std::vector<CompletionItem>& items,
    std::unordered_set<std::string>& seen,
    const driver::Compilation& compilation,
    const UnitContext& context,
    sema::DefId adt
) {
    const sema::Package& package = compilation.resolved.package;
    const sema::Resolution base{.kind = sema::ResKind::Item, .id = adt.value};
    std::vector<base::Symbol> names;
    package.member_names(base, names);

    std::ranges::sort(names, [&compilation](base::Symbol lhs, base::Symbol rhs) {
        return compilation.interner.resolve(lhs) < compilation.interner.resolve(rhs);
    });

    for (const base::Symbol name : names) {
        const sema::MemberLookup lookup =
            package.find_member(base, name, package.unit_modules[context.unit]);
        if (lookup.status != sema::MemberStatus::Found) {
            continue;
        }
        if (lookup.resolution.kind == sema::ResKind::Item ||
            lookup.resolution.kind == sema::ResKind::Builtin) {
            add_def_item(items, seen, compilation, sema::DefId{lookup.resolution.id});
        }
    }
}

void add_fields(
    std::vector<CompletionItem>& items,
    std::unordered_set<std::string>& seen,
    const driver::Compilation& compilation,
    const sema::AdtInfo& info
) {
    std::vector<const sema::Payload*> fields;
    for (const sema::Payload& payload : compilation.typed.adts.fields(info)) {
        if (!compilation.interner.resolve(payload.name).empty()) {
            fields.push_back(&payload);
        }
    }

    std::ranges::sort(fields, [&compilation](const sema::Payload* lhs, const sema::Payload* rhs) {
        return compilation.interner.resolve(lhs->name) < compilation.interner.resolve(rhs->name);
    });

    for (const sema::Payload* field : fields) {
        add_item(
            items,
            seen,
            std::string(compilation.interner.resolve(field->name)),
            show_type(compilation, field->type),
            kind_field
        );
    }
}

std::vector<CompletionItem> member_items(
    const driver::Compilation& compilation,
    const UnitContext& context,
    front::ExprId base
) {
    std::vector<CompletionItem> items;
    std::unordered_set<std::string> seen;

    const sema::Resolution& resolution = context.resolution->of(base);

    if (resolution.kind == sema::ResKind::Module) {
        add_module_members(items, seen, compilation, sema::ModuleId{resolution.id}, context.unit);
        return items;
    }
    if (resolution.kind == sema::ResKind::CNamespace) {
        return items;
    }

    sema::TypeRef type = context.types->of(base);
    type = compilation.typed.types.underlying(type);
    type = peel_references(compilation.typed.types, type);
    if (!type.valid()) {
        return items;
    }

    sema::DefId adt;
    switch (compilation.typed.types.kind(type)) {
    case sema::TypeKind::Adt:
        adt = compilation.typed.types.adt_def(type);
        break;
    case sema::TypeKind::SelfParam:
        adt = sema::DefId{compilation.typed.types.node(type).a};
        break;
    default:
        return items;
    }

    const sema::AdtInfo* info = compilation.typed.adts.find(adt);
    if (info == nullptr) {
        return items;
    }

    if (!info->is_enum) {
        add_fields(items, seen, compilation, *info);
    }
    add_type_members(items, seen, compilation, context, adt);
    return items;
}

bool contains(base::Span span, std::uint32_t offset) {
    return offset >= span.start && offset <= span.end;
}

std::vector<base::Span> block_spans(const front::Ast& ast) {
    std::vector<base::Span> blocks;
    for (std::size_t i = 0; i < ast.exprs.size(); ++i) {
        const auto id = front::ExprId{static_cast<std::uint32_t>(i)};
        if (std::holds_alternative<front::BlockExpr>(ast.exprs[id].data)) {
            blocks.push_back(ast.exprs[id].span);
        }
    }
    return blocks;
}

bool visible_in_block(
    const std::vector<base::Span>& blocks,
    base::Span declaration,
    std::uint32_t cursor
) {
    const base::Span* smallest = nullptr;
    for (const base::Span& block : blocks) {
        if (!contains(block, declaration.start)) {
            continue;
        }
        if (smallest == nullptr || block.length() < smallest->length()) {
            smallest = &block;
        }
    }
    return smallest == nullptr || contains(*smallest, cursor);
}

void add_visible_locals(
    std::vector<CompletionItem>& items,
    std::unordered_set<std::string>& seen,
    const driver::Compilation& compilation,
    const UnitContext& context,
    std::uint32_t offset
) {
    const std::optional<front::ItemId> owner = find_item(*context.ast, offset);
    if (!owner || owner->value >= context.resolution->bodies.size()) {
        return;
    }

    const sema::LocalRange range = context.resolution->bodies[owner->value];
    if (range.start + range.count > context.resolution->locals.size() ||
        range.start + range.count > context.types->locals.size()) {
        return;
    }

    const std::vector<base::Span> blocks = block_spans(*context.ast);
    struct LocalCandidate {
        CompletionItem item;
        std::uint32_t start = 0;
    };
    std::unordered_map<std::string, LocalCandidate> candidates;

    for (std::uint32_t i = 0; i < range.count; ++i) {
        const std::uint32_t index = range.start + i;
        const sema::LocalDef& local = context.resolution->locals[index];
        if (local.span.empty() || local.span.end > offset) {
            continue;
        }
        if (!visible_in_block(blocks, local.span, offset)) {
            continue;
        }

        std::string name(compilation.interner.resolve(local.name));
        if (name.empty()) {
            continue;
        }

        LocalCandidate candidate{
            .item =
                CompletionItem{
                    .label = std::move(name),
                    .detail = show_type(compilation, context.types->locals[index]),
                    .kind = kind_variable,
                },
            .start = local.span.start,
        };

        const auto existing = candidates.find(candidate.item.label);
        if (existing == candidates.end() || existing->second.start < candidate.start) {
            candidates[candidate.item.label] = std::move(candidate);
        }
    }

    std::vector<LocalCandidate> ordered;
    ordered.reserve(candidates.size());
    for (auto& [name, candidate] : candidates) {
        static_cast<void>(name);
        ordered.push_back(std::move(candidate));
    }
    std::ranges::sort(ordered, [](const LocalCandidate& lhs, const LocalCandidate& rhs) {
        if (lhs.start != rhs.start) {
            return lhs.start > rhs.start;
        }
        return lhs.item.label < rhs.item.label;
    });

    for (LocalCandidate& candidate : ordered) {
        add_item(
            items,
            seen,
            std::move(candidate.item.label),
            std::move(candidate.item.detail),
            candidate.item.kind
        );
    }
}

void add_enclosing_members(
    std::vector<CompletionItem>& items,
    std::unordered_set<std::string>& seen,
    const driver::Compilation& compilation,
    const UnitContext& context,
    std::uint32_t offset
) {
    const sema::Package& package = compilation.resolved.package;
    const std::optional<front::ItemId> owner = find_item(*context.ast, offset);
    if (!owner || owner->value >= package.item_defs[context.unit].size()) {
        return;
    }

    sema::DefId def_id = package.item_def(context.unit, *owner);
    if (!def_id.valid() || def_id.value >= package.defs.size()) {
        return;
    }

    const sema::Def& def = package.defs[def_id];
    sema::DefId type = def.parent;
    if (def.kind == sema::DefKind::Extend && type.valid() && type.value < package.defs.size()) {
        const sema::Def& extension = package.defs[type];
        if (extension.unit < package.units.size() && extension.item.valid()) {
            const front::Item& item = package.ast(extension.unit).items[extension.item];
            if (const auto* extend = std::get_if<front::ExtendItem>(&item.data)) {
                type = package.find_type_def(extension.unit, extend->target);
            }
        }
    }

    if (!type.valid()) {
        return;
    }
    const sema::AdtInfo* info = compilation.typed.adts.find(type);
    if (info == nullptr) {
        return;
    }

    if (!info->is_enum) {
        add_fields(items, seen, compilation, *info);
    }
    add_type_members(items, seen, compilation, context, type);
}

void add_current_module_items(
    std::vector<CompletionItem>& items,
    std::unordered_set<std::string>& seen,
    const driver::Compilation& compilation,
    std::uint32_t unit
) {
    const sema::Package& package = compilation.resolved.package;
    const sema::ModuleInfo& module = package.modules[package.unit_modules[unit]];

    std::vector<sema::DefId> defs;
    defs.reserve(module.items.size());
    for (const auto& [name, def] : module.items) {
        static_cast<void>(name);
        defs.push_back(def);
    }
    std::ranges::sort(defs, [&compilation, &package](sema::DefId lhs, sema::DefId rhs) {
        return compilation.interner.resolve(package.defs[lhs].name) <
            compilation.interner.resolve(package.defs[rhs].name);
    });

    for (const sema::DefId def : defs) {
        add_def_item(items, seen, compilation, def);
    }
}

void add_imports(
    std::vector<CompletionItem>& items,
    std::unordered_set<std::string>& seen,
    const driver::Compilation& compilation,
    std::uint32_t unit
) {
    const sema::Package& package = compilation.resolved.package;
    const sema::ImportTable& imports = package.unit_imports[unit];

    std::vector<base::Symbol> names;
    names.reserve(imports.size());
    for (const auto& [name, binding] : imports) {
        static_cast<void>(binding);
        names.push_back(name);
    }
    std::ranges::sort(names, [&compilation](base::Symbol lhs, base::Symbol rhs) {
        return compilation.interner.resolve(lhs) < compilation.interner.resolve(rhs);
    });

    for (const base::Symbol name : names) {
        const sema::ImportBinding& binding = imports.at(name);
        std::string label(compilation.interner.resolve(name));
        std::string detail = "C namespace";
        if (!binding.is_c) {
            const sema::ModuleInfo& module = package.modules[sema::ModuleId{binding.id}];
            detail = "module ";
            detail += compilation.interner.resolve(module.path);
        }
        add_item(items, seen, std::move(label), std::move(detail), kind_module);
    }
}

std::vector<CompletionItem> general_items(
    const driver::Compilation& compilation,
    const UnitContext& context,
    std::uint32_t offset
) {
    std::vector<CompletionItem> items;
    std::unordered_set<std::string> seen;

    add_visible_locals(items, seen, compilation, context, offset);
    add_enclosing_members(items, seen, compilation, context, offset);
    add_current_module_items(items, seen, compilation, context.unit);
    add_imports(items, seen, compilation, context.unit);
    return items;
}

std::optional<front::ExprId> member_receiver(const UnitContext& context, std::uint32_t offset) {
    std::optional<front::ExprId> best;
    std::uint32_t best_length = 0;

    for (std::size_t i = 0; i < context.ast->exprs.size(); ++i) {
        const auto id = front::ExprId{static_cast<std::uint32_t>(i)};
        const front::Expr& expr = context.ast->exprs[id];
        if (offset < expr.span.start || offset > expr.span.end) {
            continue;
        }

        front::ExprId base;
        if (const auto* field = std::get_if<front::FieldExpr>(&expr.data)) {
            base = field->base;
        } else if (const auto* call = std::get_if<front::MethodCallExpr>(&expr.data)) {
            base = call->receiver;
        } else {
            continue;
        }
        if (!base.valid() || offset <= context.ast->exprs[base].span.end) {
            continue;
        }

        if (!best || expr.span.length() < best_length) {
            best = base;
            best_length = expr.span.length();
        }
    }
    return best;
}

bool triggers_member(std::string_view text, std::uint32_t offset) {
    if (offset >= 1 && text[offset - 1] == '.' && (offset < 2 || text[offset - 2] != '.')) {
        return true;
    }
    return offset >= 2 && text[offset - 2] == '-' && text[offset - 1] == '>';
}

std::optional<std::vector<CompletionItem>> member_completion_after_trigger(
    const std::vector<Document>& documents,
    std::string_view document_uri,
    const Document& target,
    std::uint32_t offset
) {
    if (!triggers_member(target.text, offset)) {
        return std::nullopt;
    }

    std::string text = target.text;
    if (offset >= 2 && text[offset - 2] == '-' && text[offset - 1] == '>') {
        text[offset - 2] = '.';
        text[offset - 1] = ' ';
    }
    text.insert(offset, synthetic_member);

    std::vector<Document> synthetic = documents;
    for (Document& document : synthetic) {
        if (document.uri == document_uri) {
            document.text = std::move(text);
            break;
        }
    }

    AnalysisSnapshot snapshot = analyze_snapshot(synthetic);
    if (!snapshot.error.empty()) {
        return std::vector<CompletionItem>{};
    }

    const std::optional<UnitContext> context = find_unit(snapshot.compilation, document_uri);
    if (!context) {
        return std::vector<CompletionItem>{};
    }

    const std::optional<front::ExprId> base = member_receiver(*context, offset);
    if (!base) {
        return std::vector<CompletionItem>{};
    }

    return member_items(snapshot.compilation, *context, *base);
}

}

std::vector<CompletionItem>
complete(const std::vector<Document>& documents, std::string_view document_uri, Position position) {
    const Document* target = nullptr;
    for (const Document& document : documents) {
        if (document.uri == document_uri) {
            target = &document;
            break;
        }
    }
    if (target == nullptr) {
        return {};
    }

    const base::SourceFile file(target->uri, target->text);
    const std::uint32_t offset = offset_at(file, position);

    AnalysisSnapshot snapshot = analyze_snapshot(documents);
    if (snapshot.error.empty()) {
        const std::optional<UnitContext> context = find_unit(snapshot.compilation, document_uri);
        if (context) {
            const std::optional<front::ExprId> base = member_receiver(*context, offset);
            if (base) {
                return member_items(snapshot.compilation, *context, *base);
            }
        }
    }

    if (const auto items =
            member_completion_after_trigger(documents, document_uri, *target, offset)) {
        return *items;
    }

    if (!snapshot.error.empty()) {
        return {};
    }

    const std::optional<UnitContext> context = find_unit(snapshot.compilation, document_uri);
    if (!context) {
        return {};
    }
    return general_items(snapshot.compilation, *context, offset);
}

}
