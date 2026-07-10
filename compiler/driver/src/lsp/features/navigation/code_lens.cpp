#include "lsp/features/navigation/code_lens.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "ast/ast.hpp"
#include "ast/item.hpp"
#include "diagnostics/checkfree.hpp"
#include "ir/body.hpp"
#include "lower/lower.hpp"
#include "lsp/analysis/semantic.hpp"
#include "lsp/protocol/params.hpp"
#include "lsp/protocol/position.hpp"
#include "lsp/server.hpp"
#include "source_map.hpp"
#include "types/core/sig.hpp"

namespace mosaic::lsp {

namespace {

std::string lens_title(std::uint32_t checks, bool checkfree) {
    if (checks == 0) {
        return "no bounds checks";
    }

    std::string title;
    if (checkfree) {
        title = "checkfree violated: ";
    }
    title += std::to_string(checks);
    title += " bounds checks";
    return title;
}

Json lens_json(Range range, std::string title) {
    Json command = Json::object();
    command.set("title", Json::string(std::move(title)));
    command.set("command", Json::string(""));

    Json lens = Json::object();
    lens.set("range", range_json(range));
    lens.set("command", std::move(command));
    return lens;
}

}

Json code_lens_result(driver::Compilation& compilation, std::string_view document_uri) {
    const std::optional<UnitContext> context = find_unit(compilation, document_uri);
    if (!context || context->ast == nullptr) {
        return Json::array();
    }

    if (compilation.diagnostics.has_errors()) {
        return Json::array();
    }

    const mir::Mir mir = mir::lower_package(
        compilation.resolved,
        compilation.typed,
        compilation.interner,
        compilation.diagnostics,
        compilation.sources
    );
    if (compilation.diagnostics.has_errors()) {
        return Json::array();
    }

    std::vector<std::uint32_t> counts;
    counts.reserve(mir.bodies.size());
    for (const mir::Body& body : mir.bodies) {
        counts.push_back(driver::remaining_check_count(body));
    }

    const front::Ast& ast = *context->ast;
    const base::SourceFile& file = compilation.sources.file(context->file);

    Json result = Json::array();
    for (std::size_t index = 0; index < mir.bodies.size(); ++index) {
        const mir::Body& body = mir.bodies[index];
        if (body.unit != context->unit || body.kind != mir::BodyKind::Function) {
            continue;
        }
        if (body.item.value >= ast.items.size()) {
            continue;
        }

        const auto* fn = std::get_if<front::FnItem>(&ast.items[body.item].data);
        if (fn == nullptr || !fn->body.valid()) {
            continue;
        }

        const sema::FnSig* sig = compilation.typed.sigs.fn(body.def);
        if (sig == nullptr || !sig->has_body) {
            continue;
        }

        result.push(
            lens_json(range_of(file, fn->name_span), lens_title(counts[index], sig->checkfree))
        );
    }
    return result;
}

void Server::code_lens_request(const Json& id, const Json* params) {
    const std::string uri = string_field(field(params, "textDocument"), "uri");
    if (uri.empty() || !documents_.contains(uri)) {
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

    respond(id, code_lens_result(snapshot.compilation, uri));
}

}
