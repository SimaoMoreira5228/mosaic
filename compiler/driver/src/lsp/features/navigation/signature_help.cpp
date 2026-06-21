#include "lsp/features/navigation/signature_help.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "ast/ast.hpp"
#include "ast/expr.hpp"
#include "ast/item.hpp"
#include "def/def.hpp"
#include "lsp/analysis/semantic.hpp"
#include "lsp/protocol/params.hpp"
#include "lsp/server.hpp"
#include "package/package.hpp"
#include "source_map.hpp"
#include "span.hpp"

namespace mosaic::lsp {

namespace {

struct CallSite {
    std::uint32_t index = 0;
    base::Span span;
};

bool contains(base::Span span, std::uint32_t offset) {
    return !span.empty() && offset >= span.start && offset < span.end;
}

std::optional<CallSite> call_at(const front::Ast& ast, std::uint32_t offset) {
    std::optional<CallSite> best;
    for (std::size_t i = 0; i < ast.exprs.size(); ++i) {
        const auto index = static_cast<std::uint32_t>(i);
        const front::Expr& expr = ast.exprs[front::ExprId{index}];
        if (!std::holds_alternative<front::CallExpr>(expr.data) &&
            !std::holds_alternative<front::MethodCallExpr>(expr.data)) {
            continue;
        }
        if (!contains(expr.span, offset)) {
            continue;
        }
        if (!best || expr.span.length() < best->span.length()) {
            best = CallSite{.index = index, .span = expr.span};
        }
    }
    return best;
}

std::optional<sema::DefId>
callee_def(const UnitContext& context, const front::Expr& expr, std::uint32_t index) {
    if (const auto* call = std::get_if<front::CallExpr>(&expr.data)) {
        const sema::Resolution& resolution = context.resolution->of(call->callee);
        if (resolution.kind != sema::ResKind::Item && resolution.kind != sema::ResKind::Builtin) {
            return std::nullopt;
        }
        return sema::DefId{resolution.id};
    }

    if (index < context.types->methods.size() && context.types->methods[index].valid()) {
        return context.types->methods[index];
    }
    return std::nullopt;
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

std::uint32_t active_parameter(
    const front::Ast& ast,
    std::span<const front::ExprId> arguments,
    std::uint32_t offset
) {
    if (arguments.empty()) {
        return 0;
    }

    for (std::size_t i = 0; i < arguments.size(); ++i) {
        if (contains(ast.exprs[arguments[i]].span, offset)) {
            return static_cast<std::uint32_t>(i);
        }
    }
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        if (offset < ast.exprs[arguments[i]].span.start) {
            return static_cast<std::uint32_t>(i);
        }
    }
    return static_cast<std::uint32_t>(arguments.size() - 1);
}

Json signature_json(
    const driver::Compilation& compilation,
    sema::DefId def_id,
    const front::FnItem& fn,
    const front::Ast& caller_ast,
    std::span<const front::ExprId> arguments,
    std::uint32_t offset
) {
    const sema::Package& package = compilation.resolved.package;
    const front::Ast& ast = package.ast(package.defs[def_id].unit);
    const sema::UnitTypes& types = compilation.typed.units[package.defs[def_id].unit];

    std::vector<std::string> labels;
    Json parameters = Json::array();
    for (const front::Param& param : ast.params[fn.params]) {
        std::string label(compilation.interner.resolve(param.name));
        label += ": ";
        label += show_type(compilation, types.of(param.type));
        labels.push_back(label);

        Json parameter = Json::object();
        parameter.set("label", Json::string(label));
        parameters.push(std::move(parameter));
    }

    std::string display(compilation.interner.resolve(fn.name));
    display += '(';
    for (std::size_t i = 0; i < labels.size(); ++i) {
        if (i > 0) {
            display += ", ";
        }
        display += labels[i];
    }
    display += ')';
    if (fn.ret.valid()) {
        display += " -> ";
        display += show_type(compilation, types.of(fn.ret));
    }

    const std::uint32_t active = active_parameter(caller_ast, arguments, offset);

    Json signature = Json::object();
    signature.set("label", Json::string(std::move(display)));
    signature.set("parameters", std::move(parameters));
    if (!labels.empty()) {
        signature.set("activeParameter", Json::integer(static_cast<std::int64_t>(active)));
    }

    Json result = Json::object();
    result.set("activeSignature", Json::integer(0));
    if (!labels.empty()) {
        result.set("activeParameter", Json::integer(static_cast<std::int64_t>(active)));
    }

    Json signatures = Json::array();
    signatures.push(std::move(signature));
    result.set("signatures", std::move(signatures));
    return result;
}

}

Json signature_help_result(
    const driver::Compilation& compilation,
    std::string_view document_uri,
    Position position
) {
    const std::optional<UnitContext> context = find_unit(compilation, document_uri);
    if (!context || context->ast == nullptr) {
        return Json::null();
    }

    const base::SourceFile& file = compilation.sources.file(context->file);
    const std::uint32_t offset = offset_at(file, position);
    const std::optional<CallSite> site = call_at(*context->ast, offset);
    if (!site) {
        return Json::null();
    }

    const front::Expr& expr = context->ast->exprs[front::ExprId{site->index}];
    const std::optional<sema::DefId> def = callee_def(*context, expr, site->index);
    if (!def) {
        return Json::null();
    }

    const std::optional<const front::FnItem*> fn = function_of(compilation, *def);
    if (!fn) {
        return Json::null();
    }

    std::span<const front::ExprId> arguments;
    if (const auto* call = std::get_if<front::CallExpr>(&expr.data)) {
        arguments = context->ast->expr_lists[call->args];
    } else if (const auto* method = std::get_if<front::MethodCallExpr>(&expr.data)) {
        arguments = context->ast->expr_lists[method->args];
    }

    return signature_json(compilation, *def, **fn, *context->ast, arguments, offset);
}

void Server::signature_help_request(const Json& id, const Json* params) {
    const std::string uri = string_field(field(params, "textDocument"), "uri");
    if (uri.empty() || field(params, "position") == nullptr || !documents_.contains(uri)) {
        respond(id, Json::null());
        return;
    }

    const auto found = documents_.find(uri);
    const std::vector<Document> documents = gather_documents(project_key(found->second));
    AnalysisSnapshot snapshot = analyze_snapshot(documents);
    if (!snapshot.error.empty()) {
        respond(id, Json::null());
        return;
    }

    respond(id, signature_help_result(snapshot.compilation, uri, position_field(params)));
}

}
