#include "lsp/analysis/pull_diagnostics.hpp"

#include <string>
#include <utility>
#include <vector>

#include "lsp/protocol/params.hpp"
#include "lsp/server.hpp"

namespace mosaic::lsp {

namespace {

Json full_report(Json items) {
    Json report = Json::object();
    report.set("kind", Json::string("full"));
    report.set("items", std::move(items));
    return report;
}

}

Json diagnostic_report(const DocumentAnalysis& analysis, std::string_view uri) {
    for (const FileDiagnostics& file : analysis.files) {
        if (file.uri == uri) {
            return full_report(file.items);
        }
    }
    return full_report(Json::array());
}

void Server::diagnostic_request(const Json& id, const Json* params) {
    const std::string uri = string_field(field(params, "textDocument"), "uri");
    const auto found = documents_.find(uri);
    if (uri.empty() || found == documents_.end()) {
        respond(id, full_report(Json::array()));
        return;
    }

    const std::vector<Document> documents = gather_documents(project_key(found->second));
    const DocumentAnalysis analysis = analyze_documents(documents);
    if (!analysis.error.empty()) {
        Json items = Json::array();
        items.push(internal_diagnostic(analysis.error));
        respond(id, full_report(std::move(items)));
        return;
    }

    respond(id, diagnostic_report(analysis, uri));
}

}
