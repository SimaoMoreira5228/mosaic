#include "lsp/features/editing/inlay_hints.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "ast/ast.hpp"
#include "ast/expr.hpp"
#include "ast/item.hpp"
#include "ast/pattern.hpp"
#include "ast/stmt.hpp"
#include "def/def.hpp"
#include "diagnostics.hpp"
#include "ir/body.hpp"
#include "lower/lower.hpp"
#include "lsp/analysis/semantic.hpp"
#include "lsp/protocol/params.hpp"
#include "lsp/server.hpp"
#include "package/package.hpp"
#include "resolve/resolution.hpp"
#include "source_map.hpp"
#include "span.hpp"
#include "types/core/sig.hpp"
#include "types/core/typed.hpp"

namespace mosaic::lsp {

namespace {

enum class InlayHintKind : std::uint8_t {
    Type = 1,
    Parameter = 2,
};

struct InlayHint {
    Position position;
    InlayHintKind kind = InlayHintKind::Type;
    std::string label;
};

bool is_blank(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

std::string_view trimmed(std::string_view text) {
    std::size_t begin = 0;
    std::size_t end = text.size();
    while (begin < end && is_blank(text[begin])) {
        ++begin;
    }
    while (end > begin && is_blank(text[end - 1])) {
        --end;
    }
    return text.substr(begin, end - begin);
}

std::string single_line(std::string_view text, std::size_t limit = 72) {
    text = trimmed(text);
    std::string result;
    result.reserve(std::min(text.size(), limit));
    bool space = false;
    for (const char character : text) {
        if (is_blank(character)) {
            space = !result.empty();
            continue;
        }
        if (space && result.size() < limit) {
            result.push_back(' ');
        }
        space = false;
        if (result.size() >= limit) {
            result += "...";
            break;
        }
        result.push_back(character);
    }
    return result;
}

std::optional<const front::FnItem*>
function_of(const driver::Compilation& compilation, sema::DefId def_id) {
    const sema::Package& package = compilation.resolved.package;
    if (!def_id.valid() || def_id.value >= package.defs.size()) {
        return std::nullopt;
    }

    const sema::Def& def = package.defs[def_id];
    if (def.kind != sema::DefKind::Fn && def.kind != sema::DefKind::Method) {
        return std::nullopt;
    }
    if (def.unit >= package.units.size() || !def.item.valid()) {
        return std::nullopt;
    }

    const front::Ast& ast = package.ast(def.unit);
    if (def.item.value >= ast.items.size()) {
        return std::nullopt;
    }

    const auto* fn = std::get_if<front::FnItem>(&ast.items[def.item].data);
    if (fn == nullptr) {
        return std::nullopt;
    }
    return fn;
}

std::optional<sema::DefId> callee_def(const UnitContext& context, const front::CallExpr& call) {
    const sema::Resolution& resolution = context.resolution->of(call.callee);
    if (resolution.kind != sema::ResKind::Item && resolution.kind != sema::ResKind::Builtin) {
        return std::nullopt;
    }
    return sema::DefId{resolution.id};
}

void add_type_hint(
    const driver::Compilation& compilation,
    const UnitContext& context,
    const base::SourceFile& file,
    const front::Ast& ast,
    std::uint32_t start,
    std::uint32_t end,
    std::vector<InlayHint>& out
) {
    for (std::size_t i = 0; i < ast.stmts.size(); ++i) {
        const front::Stmt& stmt = ast.stmts[front::StmtId{static_cast<std::uint32_t>(i)}];
        const auto* binding = std::get_if<front::LetStmt>(&stmt.data);
        if (binding == nullptr || binding->type.valid() || !binding->pattern.valid()) {
            continue;
        }

        const front::Pattern& pattern = ast.patterns[binding->pattern];
        const auto* name = std::get_if<front::BindingPattern>(&pattern.data);
        if (name == nullptr || name->name_span.empty()) {
            continue;
        }

        const std::uint32_t offset = name->name_span.end;
        if (offset < start || offset > end) {
            continue;
        }

        const sema::TypeRef type = context.types->of(binding->pattern);
        if (!type.valid()) {
            continue;
        }

        out.push_back(
            InlayHint{
                .position = position_at(file, offset),
                .kind = InlayHintKind::Type,
                .label = ": " + show_type(compilation, type),
            }
        );
    }
}

void add_argument_hints(
    const driver::Compilation& compilation,
    const UnitContext& context,
    const base::SourceFile& file,
    std::uint32_t start,
    std::uint32_t end,
    std::vector<InlayHint>& out
) {
    const front::Ast& ast = *context.ast;
    const sema::Package& package = compilation.resolved.package;

    for (std::size_t i = 0; i < ast.exprs.size(); ++i) {
        const auto index = static_cast<std::uint32_t>(i);
        const front::Expr& expr = ast.exprs[front::ExprId{index}];

        std::optional<sema::DefId> def;
        std::span<const front::ExprId> arguments;

        if (const auto* call = std::get_if<front::CallExpr>(&expr.data)) {
            def = callee_def(context, *call);
            arguments = ast.expr_lists[call->args];
        } else if (const auto* method = std::get_if<front::MethodCallExpr>(&expr.data)) {
            if (index < context.types->methods.size() && context.types->methods[index].valid()) {
                def = context.types->methods[index];
            }
            arguments = ast.expr_lists[method->args];
        } else {
            continue;
        }

        if (!def) {
            continue;
        }

        const std::optional<const front::FnItem*> fn = function_of(compilation, *def);
        if (!fn || (*fn)->params.count == 0) {
            continue;
        }

        const sema::Def& target = package.defs[*def];
        const front::Ast& target_ast = package.ast(target.unit);
        const std::span<const front::Param> params = target_ast.params[(*fn)->params];

        const std::size_t count = std::min(arguments.size(), params.size());
        for (std::size_t argument = 0; argument < count; ++argument) {
            const base::Span span = ast.exprs[arguments[argument]].span;
            if (span.empty()) {
                continue;
            }

            const std::string_view text = trimmed(file.slice(span));
            if (text == compilation.interner.resolve(params[argument].name)) {
                continue;
            }
            if (span.start < start || span.start > end) {
                continue;
            }

            out.push_back(
                InlayHint{
                    .position = position_at(file, span.start),
                    .kind = InlayHintKind::Parameter,
                    .label = std::string(compilation.interner.resolve(params[argument].name)) + ":",
                }
            );
        }
    }
}

void add_cleanup_hints(
    const driver::Compilation& compilation,
    const mir::Mir& mir,
    const UnitContext& context,
    const base::SourceFile& file,
    std::uint32_t start,
    std::uint32_t end,
    std::vector<InlayHint>& out
) {
    std::set<std::pair<std::uint32_t, std::string>> seen;
    const auto add = [&](std::uint32_t offset, const std::string& label) {
        if (offset < start || offset > end || !seen.emplace(offset, label).second) {
            return;
        }
        out.push_back(
            InlayHint{
                .position = position_at(file, offset),
                .kind = InlayHintKind::Type,
                .label = label,
            }
        );
    };

    for (const mir::Body& body : mir.bodies) {
        if (body.unit != context.unit) {
            continue;
        }
        for (const mir::BasicBlock& block : body.blocks) {
            for (const mir::Statement& statement : body.statements_of(block)) {
                const base::Span location = [&]() -> base::Span {
                    if (const auto* drop = std::get_if<mir::DropIfAvailable>(&statement.data)) {
                        if (!drop->run_glue) {
                            return {};
                        }
                        return drop->point.empty() ? statement.span : drop->point;
                    }
                    if (const auto* require = std::get_if<mir::RequireConsumed>(&statement.data)) {
                        return require->exit.empty() ? statement.span : require->exit;
                    }
                    return {};
                }();
                if (location.empty()) {
                    continue;
                }

                mir::LocalId local{};
                bool require = false;
                if (const auto* drop = std::get_if<mir::DropIfAvailable>(&statement.data)) {
                    local = drop->place.local;
                } else if (
                    const auto* consumed = std::get_if<mir::RequireConsumed>(&statement.data)
                ) {
                    local = consumed->place.local;
                    require = true;
                } else {
                    continue;
                }
                if (local.value == 0 || local.value >= body.locals.size() ||
                    !body.locals[local.value].has_name) {
                    continue;
                }

                std::string label = require ? "cleanup: consume " : "cleanup: drop ";
                label += compilation.interner.resolve(body.locals[local.value].name);
                add(location.end, label);
            }
        }
    }
}

void add_defer_hints(
    const mir::Mir& mir,
    const UnitContext& context,
    const base::SourceFile& file,
    std::uint32_t start,
    std::uint32_t end,
    std::vector<InlayHint>& out
) {
    std::set<std::pair<std::uint32_t, std::string>> seen;
    struct Deferred {
        std::uint32_t id = 0;
        const mir::Obligation* obligation = nullptr;
    };
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<Deferred>> pending;

    for (const mir::Body& body : mir.bodies) {
        if (body.unit != context.unit) {
            continue;
        }
        for (const mir::BasicBlock& block : body.blocks) {
            for (const mir::Statement& statement : body.statements_of(block)) {
                const auto* event = std::get_if<mir::ObligationEvent>(&statement.data);
                if (event == nullptr || event->action != mir::ObligationAction::Run ||
                    event->point.empty() || event->id.value >= body.obligations.size()) {
                    continue;
                }
                const mir::Obligation& obligation = body.obligations[event->id.value];
                if (obligation.kind != mir::ObligationKind::Defer &&
                    obligation.kind != mir::ObligationKind::ErrDefer) {
                    continue;
                }
                pending[{event->point.start, event->point.end}].push_back(
                    Deferred{.id = event->id.value, .obligation = &obligation}
                );
            }
        }
    }

    for (auto& [point, items] : pending) {
        const std::uint32_t offset = point.second;
        if (offset < start || offset > end) {
            continue;
        }
        std::ranges::sort(items, [](const Deferred& lhs, const Deferred& rhs) {
            return lhs.id > rhs.id;
        });
        for (const Deferred& deferred : items) {
            if (deferred.obligation == nullptr) {
                continue;
            }
            const mir::Obligation& obligation = *deferred.obligation;
            if (obligation.span.empty() || obligation.span.end > file.text().size()) {
                continue;
            }
            std::string label = "runs " + single_line(file.slice(obligation.span));
            if (label == "runs " || !seen.emplace(offset, label).second) {
                continue;
            }
            out.push_back(
                InlayHint{
                    .position = position_at(file, offset),
                    .kind = InlayHintKind::Type,
                    .label = std::move(label),
                }
            );
        }
    }
}

void add_try_hints(
    const driver::Compilation& compilation,
    const UnitContext& context,
    const base::SourceFile& file,
    std::uint32_t start,
    std::uint32_t end,
    std::vector<InlayHint>& out
) {
    const front::Ast& ast = *context.ast;
    for (std::size_t i = 0; i < ast.exprs.size(); ++i) {
        const front::Expr& expr = ast.exprs[front::ExprId{static_cast<std::uint32_t>(i)}];
        if (!std::holds_alternative<front::TryExpr>(expr.data)) {
            continue;
        }
        if (i >= context.types->methods.size() || !context.types->methods[i].valid()) {
            continue;
        }
        const sema::DefId method = context.types->methods[i];
        const sema::FromImpl* conversion = nullptr;
        for (const sema::FromImpl& impl : compilation.typed.sigs.froms()) {
            if (impl.method == method) {
                conversion = &impl;
                break;
            }
        }
        if (conversion == nullptr) {
            continue;
        }
        const std::uint32_t offset = expr.span.end;
        if (offset < start || offset > end) {
            continue;
        }

        std::string label = "try: From<";
        label += show_type(compilation, conversion->source);
        label += "> -> ";
        label += compilation.interner.resolve(
            compilation.resolved.package.defs[conversion->target].name
        );
        out.push_back(
            InlayHint{
                .position = position_at(file, offset),
                .kind = InlayHintKind::Type,
                .label = std::move(label),
            }
        );
    }
}

std::vector<InlayHint> collect_hints(
    driver::Compilation& compilation,
    std::string_view document_uri,
    Range range,
    const InlayHintSettings& settings
) {
    std::vector<InlayHint> hints;

    const std::optional<UnitContext> context = find_unit(compilation, document_uri);
    if (!context || context->ast == nullptr) {
        return hints;
    }

    const base::SourceFile& file = compilation.sources.file(context->file);
    std::uint32_t start = offset_at(file, range.start);
    std::uint32_t end = offset_at(file, range.end);
    if (end < start) {
        std::swap(start, end);
    }

    if (settings.types) {
        add_type_hint(compilation, *context, file, *context->ast, start, end, hints);
    }
    if (settings.parameters) {
        add_argument_hints(compilation, *context, file, start, end, hints);
    }
    if (settings.try_conversions) {
        add_try_hints(compilation, *context, file, start, end, hints);
    }

    if (settings.cleanup || settings.defers) {
        base::Diagnostics diagnostics;
        const mir::Mir mir = mir::lower_package(
            compilation.resolved,
            compilation.typed,
            compilation.interner,
            diagnostics,
            compilation.sources
        );
        if (!diagnostics.has_errors()) {
            if (settings.cleanup) {
                add_cleanup_hints(compilation, mir, *context, file, start, end, hints);
            }
            if (settings.defers) {
                add_defer_hints(mir, *context, file, start, end, hints);
            }
        }
    }

    std::ranges::stable_sort(hints, [](const InlayHint& lhs, const InlayHint& rhs) {
        if (lhs.position.line != rhs.position.line) {
            return lhs.position.line < rhs.position.line;
        }
        return lhs.position.character < rhs.position.character;
    });
    return hints;
}

}

Json inlay_hints_result(
    driver::Compilation& compilation,
    std::string_view document_uri,
    Range range,
    const InlayHintSettings& settings
) {
    Json result = Json::array();
    for (const InlayHint& hint : collect_hints(compilation, document_uri, range, settings)) {
        Json position = Json::object();
        position.set("line", Json::integer(static_cast<std::int64_t>(hint.position.line)));
        position.set(
            "character",
            Json::integer(static_cast<std::int64_t>(hint.position.character))
        );

        Json item = Json::object();
        item.set("position", std::move(position));
        item.set("label", Json::string(hint.label));
        item.set("kind", Json::integer(static_cast<std::int64_t>(hint.kind)));
        result.push(std::move(item));
    }
    return result;
}

void Server::did_change_configuration(const Json* params) {
    update_inlay_settings(field(params, "settings"));
}

void Server::update_inlay_settings(const Json* settings) {
    if (settings == nullptr || !settings->is_object()) {
        return;
    }

    const auto set_flag = [&](const Json* object, std::string_view key, bool& target) {
        const Json* value = object->find(key);
        if (value != nullptr && value->is_bool()) {
            target = value->as_bool();
        }
    };

    set_flag(settings, "types", inlay_settings_.types);
    set_flag(settings, "typeHints", inlay_settings_.types);
    set_flag(settings, "parameters", inlay_settings_.parameters);
    set_flag(settings, "parameterHints", inlay_settings_.parameters);
    set_flag(settings, "cleanup", inlay_settings_.cleanup);
    set_flag(settings, "cleanupPoints", inlay_settings_.cleanup);
    set_flag(settings, "cleanup_points", inlay_settings_.cleanup);
    set_flag(settings, "defers", inlay_settings_.defers);
    set_flag(settings, "defer", inlay_settings_.defers);
    set_flag(settings, "deferHints", inlay_settings_.defers);
    set_flag(settings, "defer_hints", inlay_settings_.defers);
    set_flag(settings, "try", inlay_settings_.try_conversions);
    set_flag(settings, "tryConversions", inlay_settings_.try_conversions);
    set_flag(settings, "try_conversions", inlay_settings_.try_conversions);

    if (const Json* nested = settings->find("inlayHints");
        nested != nullptr && nested->is_object() && nested != settings) {
        update_inlay_settings(nested);
    }
    if (const Json* nested = settings->find("mosaic");
        nested != nullptr && nested->is_object() && nested != settings) {
        update_inlay_settings(nested);
    }
}

}
