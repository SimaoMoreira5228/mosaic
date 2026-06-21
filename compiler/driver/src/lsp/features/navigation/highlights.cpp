#include "lsp/features/navigation/highlights.hpp"

#include <string>
#include <utility>
#include <vector>

#include "lsp/features/navigation/references.hpp"
#include "lsp/protocol/params.hpp"
#include "lsp/server.hpp"

namespace mosaic::lsp {

Json document_highlights_result(
    const driver::Compilation& compilation,
    std::string_view document_uri,
    Position position
) {
    Json result = Json::array();
    for (const DocumentHighlight& highlight : highlights(compilation, document_uri, position)) {
        Json item = Json::object();
        item.set("range", range_json(highlight.range));
        item.set("kind", Json::integer(highlight.kind));
        result.push(std::move(item));
    }
    return result;
}

void Server::document_highlight_request(const Json& id, const Json* params) {
    const std::string uri = string_field(field(params, "textDocument"), "uri");
    const auto found = documents_.find(uri);
    if (uri.empty() || found == documents_.end() || field(params, "position") == nullptr) {
        respond(id, Json::array());
        return;
    }

    const std::vector<Document> documents = gather_documents(project_key(found->second));
    AnalysisSnapshot snapshot = analyze_snapshot(documents);
    if (!snapshot.error.empty()) {
        respond(id, Json::array());
        return;
    }

    respond(id, document_highlights_result(snapshot.compilation, uri, position_field(params)));
}

}
