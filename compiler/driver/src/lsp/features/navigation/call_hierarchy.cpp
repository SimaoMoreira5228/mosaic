#include "lsp/features/navigation/call_hierarchy.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "ast/item.hpp"
#include "def/def.hpp"
#include "diagnostics.hpp"
#include "ir/body.hpp"
#include "lower/lower.hpp"
#include "lsp/analysis/semantic.hpp"
#include "lsp/features/navigation/document_symbols.hpp"
#include "lsp/features/navigation/symbols.hpp"
#include "lsp/protocol/params.hpp"
#include "lsp/protocol/uri.hpp"
#include "lsp/server.hpp"
#include "package/package.hpp"
#include "source_map.hpp"

namespace mosaic::lsp {

namespace {

bool is_callable(const driver::Compilation& compilation, sema::DefId def_id) {
    const sema::Package& package = compilation.resolved.package;
    if (!def_id.valid() || def_id.value >= package.defs.size()) {
        return false;
    }
    const sema::DefKind kind = package.defs[def_id].kind;
    return kind == sema::DefKind::Fn || kind == sema::DefKind::Method;
}

std::optional<sema::DefId> def_from_position(
    const driver::Compilation& compilation,
    std::string_view document_uri,
    Position position
) {
    const std::optional<UnitContext> context = find_unit(compilation, document_uri);
    if (!context || context->ast == nullptr) {
        return std::nullopt;
    }

    const base::SourceFile& file = compilation.sources.file(context->file);
    const std::uint32_t offset = offset_at(file, position);
    if (const std::optional<Node> node = find_node(*context->ast, offset)) {
        if (const std::optional<SymbolTarget> target =
                symbol_at(compilation, *context, *node, offset)) {
            if (target->kind == SymbolKind::Def && is_callable(compilation, target->def)) {
                return target->def;
            }
        }
    }

    const std::optional<front::ItemId> item = find_item(*context->ast, offset);
    if (!item || item->value >= context->ast->items.size()) {
        return std::nullopt;
    }
    const sema::Package& package = compilation.resolved.package;
    if (context->unit >= package.item_defs.size() ||
        item->value >= package.item_defs[context->unit].size()) {
        return std::nullopt;
    }
    const sema::DefId def = package.item_def(context->unit, *item);
    if (!is_callable(compilation, def)) {
        return std::nullopt;
    }

    const front::Item& node = context->ast->items[*item];
    base::Span name_span;
    if (const auto* fn = std::get_if<front::FnItem>(&node.data)) {
        name_span = fn->name_span;
    }
    if (name_span.empty() || offset < name_span.start || offset >= name_span.end) {
        return std::nullopt;
    }
    return def;
}

Json call_hierarchy_item(const driver::Compilation& compilation, sema::DefId def_id) {
    const sema::Package& package = compilation.resolved.package;
    const sema::Def& def = package.defs[def_id];
    const base::SourceFile& file = compilation.sources.file(package.units[def.unit].file);
    const base::Span full_span = def.span.empty() ? def.name_span : def.span;
    const base::Span selection = def.name_span.empty() ? def.span : def.name_span;
    const bool method = def.kind == sema::DefKind::Method;

    Json data = Json::object();
    data.set("unit", Json::integer(static_cast<std::int64_t>(def.unit)));
    data.set("def", Json::integer(static_cast<std::int64_t>(def_id.value)));

    Json item = Json::object();
    item.set("name", Json::string(std::string(compilation.interner.resolve(def.name))));
    item.set(
        "kind",
        Json::integer(symbol_kind(method ? OutlineKind::Method : OutlineKind::Function))
    );
    item.set("detail", Json::string(signature(compilation, def_id)));
    item.set("uri", Json::string(path_to_uri(file.path())));
    item.set("range", range_json(range_of(file, full_span)));
    item.set("selectionRange", range_json(range_of(file, selection)));
    item.set("data", std::move(data));
    return item;
}

std::optional<sema::DefId> def_from_item(const driver::Compilation& compilation, const Json* item) {
    if (item == nullptr || !item->is_object()) {
        return std::nullopt;
    }

    const Json* data = item->find("data");
    if (data != nullptr && data->is_object()) {
        const std::int64_t def = integer_field(data, "def", -1);
        if (def >= 0) {
            const sema::DefId candidate{static_cast<std::uint32_t>(def)};
            if (is_callable(compilation, candidate)) {
                return candidate;
            }
        }
    }

    const std::string uri = string_field(item, "uri");
    if (uri.empty()) {
        return std::nullopt;
    }
    const Json* selection = field(item, "selectionRange");
    if (selection == nullptr) {
        return std::nullopt;
    }
    return def_from_position(compilation, uri, position_of(field(selection, "start")));
}

struct CallEntry {
    base::FileId file;
    base::Span span;
};

struct OutgoingEntry {
    sema::DefId callee;
    base::FileId file;
    base::Span span;
};

std::optional<mir::Mir> lower_mir(driver::Compilation& compilation) {
    base::Diagnostics diagnostics;
    mir::Mir mir = mir::lower_package(
        compilation.resolved,
        compilation.typed,
        compilation.interner,
        diagnostics,
        compilation.sources
    );
    if (diagnostics.has_errors()) {
        return std::nullopt;
    }
    return mir;
}

void append_range(Json& ranges, const driver::Compilation& compilation, const CallEntry& entry) {
    const base::SourceFile& file = compilation.sources.file(entry.file);
    ranges.push(range_json(range_of(file, entry.span)));
}

}

Json prepare_call_hierarchy(
    const driver::Compilation& compilation,
    std::string_view document_uri,
    Position position
) {
    Json result = Json::array();
    const std::optional<sema::DefId> def = def_from_position(compilation, document_uri, position);
    if (!def) {
        return result;
    }
    result.push(call_hierarchy_item(compilation, *def));
    return result;
}

Json call_hierarchy_incoming(driver::Compilation& compilation, const Json* item) {
    const std::optional<sema::DefId> target = def_from_item(compilation, item);
    if (!target) {
        return Json::array();
    }
    const std::optional<mir::Mir> mir = lower_mir(compilation);
    if (!mir) {
        return Json::array();
    }

    const sema::Package& package = compilation.resolved.package;
    struct Incoming {
        sema::DefId caller;
        std::vector<CallEntry> ranges;
    };
    std::map<std::uint32_t, Incoming> grouped;

    for (const mir::Body& body : mir->bodies) {
        if (body.kind != mir::BodyKind::Function || !is_callable(compilation, body.def)) {
            continue;
        }
        for (const mir::BasicBlock& block : body.blocks) {
            const auto* call = std::get_if<mir::Call>(&block.terminator.data);
            if (call == nullptr || call->callee.kind != mir::CalleeKind::Direct ||
                call->callee.def != *target || block.terminator.span.empty()) {
                continue;
            }
            const base::FileId file = package.units[body.unit].file;
            Incoming& entry = grouped[body.def.value];
            entry.caller = body.def;
            const CallEntry candidate{.file = file, .span = block.terminator.span};
            const bool duplicate = std::ranges::any_of(entry.ranges, [&](const CallEntry& other) {
                return other.file == candidate.file && other.span == candidate.span;
            });
            if (!duplicate) {
                entry.ranges.push_back(candidate);
            }
        }
    }

    Json result = Json::array();
    for (const auto& [key, entry] : grouped) {
        static_cast<void>(key);
        Json ranges = Json::array();
        for (const CallEntry& range : entry.ranges) {
            append_range(ranges, compilation, range);
        }
        Json call = Json::object();
        call.set("from", call_hierarchy_item(compilation, entry.caller));
        call.set("fromRanges", std::move(ranges));
        result.push(std::move(call));
    }
    return result;
}

Json call_hierarchy_outgoing(driver::Compilation& compilation, const Json* item) {
    const std::optional<sema::DefId> source = def_from_item(compilation, item);
    if (!source) {
        return Json::array();
    }
    const std::optional<mir::Mir> mir = lower_mir(compilation);
    if (!mir) {
        return Json::array();
    }

    const sema::Package& package = compilation.resolved.package;
    struct Outgoing {
        sema::DefId callee;
        std::vector<CallEntry> ranges;
    };
    std::map<std::uint32_t, Outgoing> grouped;

    for (const mir::Body& body : mir->bodies) {
        if (body.def != *source) {
            continue;
        }
        const base::FileId file = package.units[body.unit].file;
        for (const mir::BasicBlock& block : body.blocks) {
            const auto* call = std::get_if<mir::Call>(&block.terminator.data);
            if (call == nullptr || call->callee.kind != mir::CalleeKind::Direct ||
                !is_callable(compilation, call->callee.def) || block.terminator.span.empty()) {
                continue;
            }
            Outgoing& entry = grouped[call->callee.def.value];
            entry.callee = call->callee.def;
            const CallEntry candidate{.file = file, .span = block.terminator.span};
            const bool duplicate = std::ranges::any_of(entry.ranges, [&](const CallEntry& other) {
                return other.file == candidate.file && other.span == candidate.span;
            });
            if (!duplicate) {
                entry.ranges.push_back(candidate);
            }
        }
    }

    Json result = Json::array();
    for (const auto& [key, entry] : grouped) {
        static_cast<void>(key);
        Json ranges = Json::array();
        for (const CallEntry& range : entry.ranges) {
            append_range(ranges, compilation, range);
        }
        Json call = Json::object();
        call.set("to", call_hierarchy_item(compilation, entry.callee));
        call.set("fromRanges", std::move(ranges));
        result.push(std::move(call));
    }
    return result;
}

void Server::prepare_call_hierarchy_request(const Json& id, const Json* params) {
    const std::string uri = string_field(field(params, "textDocument"), "uri");
    if (uri.empty() || field(params, "position") == nullptr || !documents_.contains(uri)) {
        respond(id, Json::array());
        return;
    }

    const auto found = documents_.find(uri);
    const std::vector<Document> documents = gather_documents(project_key(found->second));
    AnalysisSnapshot snapshot = analyze_snapshot(documents);
    if (!snapshot.error.empty()) {
        respond(id, Json::array());
        return;
    }

    respond(id, prepare_call_hierarchy(snapshot.compilation, uri, position_field(params)));
}

void Server::incoming_calls_request(const Json& id, const Json* params) {
    const Json* item = field(params, "item");
    if (item == nullptr || !item->is_object()) {
        respond(id, Json::array());
        return;
    }

    std::vector<Document> documents;
    const std::string uri = string_field(item, "uri");
    if (!uri.empty()) {
        const Document probe{.uri = uri, .text = {}, .version = 0};
        documents = gather_documents(project_key(probe));
    }
    if (documents.empty() && !documents_.empty()) {
        documents = gather_documents(project_key(documents_.begin()->second));
    }
    AnalysisSnapshot snapshot = analyze_snapshot(documents);
    if (!snapshot.error.empty()) {
        respond(id, Json::array());
        return;
    }

    respond(id, call_hierarchy_incoming(snapshot.compilation, item));
}

void Server::outgoing_calls_request(const Json& id, const Json* params) {
    const Json* item = field(params, "item");
    if (item == nullptr || !item->is_object()) {
        respond(id, Json::array());
        return;
    }

    std::vector<Document> documents;
    const std::string uri = string_field(item, "uri");
    if (!uri.empty()) {
        documents = gather_documents(project_key(Document{.uri = uri, .text = {}, .version = 0}));
    }
    if (documents.empty() && !documents_.empty()) {
        documents = gather_documents(project_key(documents_.begin()->second));
    }
    AnalysisSnapshot snapshot = analyze_snapshot(documents);
    if (!snapshot.error.empty()) {
        respond(id, Json::array());
        return;
    }

    respond(id, call_hierarchy_outgoing(snapshot.compilation, item));
}

}
