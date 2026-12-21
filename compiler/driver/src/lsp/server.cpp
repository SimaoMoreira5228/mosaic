#include "lsp/server.hpp"

#include <algorithm>
#include <exception>
#include <iostream>
#include <utility>

#include "lsp/features/editing/formatting.hpp"
#include "lsp/features/navigation/call_hierarchy.hpp"
#include "lsp/protocol/framing.hpp"
#include "lsp/protocol/params.hpp"

namespace mosaic::lsp {

Server::Server(std::istream& input, std::ostream& output) : input_(input), output_(output) {
}

int Server::run() {
    std::string body;

    while (!exit_requested_ && read_frame(input_, body)) {
        Json error_id = Json::null();
        try {
            const std::expected<Json, std::string> parsed = parse_json(body);
            if (!parsed) {
                respond_error(Json::null(), -32700, "Parse error: " + parsed.error());
                continue;
            }

            const Json* id = parsed->find("id");
            if (id != nullptr) {
                error_id = *id;
            }
            handle_message(*parsed);
        } catch (const std::exception& error) {
            respond_error(error_id, -32603, std::string("Internal error: ") + error.what());
        } catch (...) {
            respond_error(error_id, -32603, "Internal error");
        }
    }

    return exit_code_;
}

void Server::handle_message(const Json& message) {
    if (!message.is_object()) {
        respond_error(Json::null(), -32600, "Invalid Request");
        return;
    }

    const Json* method_value = message.find("method");
    const Json* id = message.find("id");

    if (method_value == nullptr) {
        if (id != nullptr &&
            (message.find("result") != nullptr || message.find("error") != nullptr)) {
            return;
        }
        respond_error(id != nullptr ? *id : Json::null(), -32600, "Invalid Request");
        return;
    }

    if (!method_value->is_string()) {
        respond_error(id != nullptr ? *id : Json::null(), -32600, "Invalid Request");
        return;
    }

    const std::string method = method_value->as_string();
    const Json* params = message.find("params");

    if (id != nullptr) {
        handle_request(method, *id, params);
    } else {
        handle_notification(method, params);
    }
}

void Server::handle_request(std::string_view method, const Json& id, const Json* params) {
    if (method == "initialize") {
        initialize(id, params);
        return;
    }
    if (method == "textDocument/hover") {
        hover_request(id, params);
        return;
    }
    if (method == "textDocument/definition") {
        definition_request(id, params);
        return;
    }
    if (method == "textDocument/completion") {
        completion_request(id, params);
        return;
    }
    if (method == "textDocument/semanticTokens/full") {
        semantic_tokens_request(id, params);
        return;
    }
    if (method == "textDocument/inlayHint") {
        inlay_hint_request(id, params);
        return;
    }
    if (method == "textDocument/references") {
        references_request(id, params);
        return;
    }
    if (method == "textDocument/rename") {
        rename_request(id, params);
        return;
    }
    if (method == "textDocument/codeAction") {
        code_action_request(id, params);
        return;
    }
    if (method == "textDocument/documentSymbol") {
        document_symbol_request(id, params);
        return;
    }
    if (method == "workspace/symbol") {
        workspace_symbol_request(id, params);
        return;
    }
    if (method == "textDocument/signatureHelp") {
        signature_help_request(id, params);
        return;
    }
    if (method == "textDocument/foldingRange") {
        folding_range_request(id, params);
        return;
    }
    if (method == "textDocument/diagnostic") {
        diagnostic_request(id, params);
        return;
    }
    if (method == "textDocument/documentHighlight") {
        document_highlight_request(id, params);
        return;
    }
    if (method == "textDocument/codeLens") {
        code_lens_request(id, params);
        return;
    }
    if (method == "textDocument/formatting") {
        formatting_request(id, params);
        return;
    }
    if (method == "textDocument/prepareCallHierarchy") {
        prepare_call_hierarchy_request(id, params);
        return;
    }
    if (method == "callHierarchy/incomingCalls") {
        incoming_calls_request(id, params);
        return;
    }
    if (method == "callHierarchy/outgoingCalls") {
        outgoing_calls_request(id, params);
        return;
    }
    if (method == "shutdown") {
        shutting_down_ = true;
        respond(id, Json::null());
        return;
    }

    respond_error(id, -32601, "Method not found: " + std::string(method));
}

void Server::handle_notification(std::string_view method, const Json* params) {
    if (method == "initialized") {
        return;
    }
    if (method == "exit") {
        exit_requested_ = true;
        exit_code_ = shutting_down_ ? 0 : 1;
        return;
    }
    if (method == "textDocument/didOpen") {
        did_open(params);
        return;
    }
    if (method == "textDocument/didChange") {
        did_change(params);
        return;
    }
    if (method == "textDocument/didSave") {
        did_save(params);
        return;
    }
    if (method == "textDocument/didClose") {
        did_close(params);
        return;
    }
    if (method == "workspace/didChangeConfiguration") {
        did_change_configuration(params);
        return;
    }
}

void Server::initialize(const Json& id, const Json* params) {
    update_inlay_settings(field(params, "initializationOptions"));

    Json sync = Json::object();
    sync.set("openClose", Json::boolean(true));
    sync.set("change", Json::integer(1));
    sync.set("save", Json::boolean(true));

    Json capabilities = Json::object();
    capabilities.set("textDocumentSync", std::move(sync));
    capabilities.set("positionEncoding", Json::string("utf-16"));
    capabilities.set("hoverProvider", Json::boolean(true));
    capabilities.set("definitionProvider", Json::boolean(true));
    capabilities.set("referencesProvider", Json::boolean(true));
    capabilities.set("renameProvider", Json::boolean(true));
    capabilities.set("codeActionProvider", Json::boolean(true));
    capabilities.set("documentSymbolProvider", Json::boolean(true));
    capabilities.set("workspaceSymbolProvider", Json::boolean(true));
    capabilities.set("foldingRangeProvider", Json::boolean(true));
    capabilities.set("documentHighlightProvider", Json::boolean(true));
    capabilities.set("documentFormattingProvider", Json::boolean(true));
    capabilities.set("callHierarchyProvider", Json::boolean(true));

    Json diagnostic_provider = Json::object();
    diagnostic_provider.set("interFileDependencies", Json::boolean(false));
    diagnostic_provider.set("workspaceDiagnostics", Json::boolean(false));
    capabilities.set("diagnosticProvider", std::move(diagnostic_provider));

    Json signature_triggers = Json::array();
    signature_triggers.push(Json::string("("));
    signature_triggers.push(Json::string(","));

    Json signature_help = Json::object();
    signature_help.set("triggerCharacters", std::move(signature_triggers));
    capabilities.set("signatureHelpProvider", std::move(signature_help));

    Json triggers = Json::array();
    triggers.push(Json::string("."));
    triggers.push(Json::string(":"));

    Json completion = Json::object();
    completion.set("triggerCharacters", std::move(triggers));

    capabilities.set("completionProvider", std::move(completion));

    Json token_types = Json::array();
    for (const std::string_view name : semantic_token_types()) {
        token_types.push(Json::string(std::string(name)));
    }

    Json legend = Json::object();
    legend.set("tokenTypes", std::move(token_types));
    legend.set("tokenModifiers", Json::array());

    Json semantic = Json::object();
    semantic.set("legend", std::move(legend));
    semantic.set("full", Json::boolean(true));

    capabilities.set("semanticTokensProvider", std::move(semantic));

    Json inlay = Json::object();
    inlay.set("resolveProvider", Json::boolean(false));
    capabilities.set("inlayHintProvider", std::move(inlay));

    Json code_lens = Json::object();
    code_lens.set("resolveProvider", Json::boolean(false));
    capabilities.set("codeLensProvider", std::move(code_lens));

    Json info = Json::object();
    info.set("name", Json::string("mosaic"));
    info.set("version", Json::string(MOSAIC_VERSION));

    Json result = Json::object();
    result.set("capabilities", std::move(capabilities));
    result.set("serverInfo", std::move(info));

    respond(id, std::move(result));
}

void Server::hover_request(const Json& id, const Json* params) {
    const Json* text_document = field(params, "textDocument");
    const std::string uri = string_field(text_document, "uri");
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

    const std::optional<Hover> hovered = hover(snapshot.compilation, uri, position_field(params));
    if (!hovered) {
        respond(id, Json::null());
        return;
    }

    std::string value = "```mosaic\n";
    value += hovered->code;
    value += "\n```";
    if (!hovered->doc.empty()) {
        value += "\n\n";
        value += hovered->doc;
    }

    Json contents = Json::object();
    contents.set("kind", Json::string("markdown"));
    contents.set("value", Json::string(std::move(value)));

    Json result = Json::object();
    result.set("contents", std::move(contents));
    result.set("range", range_json(hovered->range));
    respond(id, std::move(result));
}

void Server::definition_request(const Json& id, const Json* params) {
    const Json* text_document = field(params, "textDocument");
    const std::string uri = string_field(text_document, "uri");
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

    const std::optional<Definition> defined =
        definition(snapshot.compilation, uri, position_field(params));
    if (!defined) {
        respond(id, Json::null());
        return;
    }

    Json result = Json::object();
    result.set("uri", Json::string(defined->uri));
    result.set("range", range_json(defined->range));
    respond(id, std::move(result));
}

void Server::completion_request(const Json& id, const Json* params) {
    const Json* text_document = field(params, "textDocument");
    const std::string uri = string_field(text_document, "uri");
    if (uri.empty() || field(params, "position") == nullptr || !documents_.contains(uri)) {
        respond(id, Json::null());
        return;
    }

    const auto found = documents_.find(uri);
    const std::vector<Document> documents = gather_documents(project_key(found->second));
    const std::vector<CompletionItem> completions =
        complete(documents, uri, position_field(params));

    Json items = Json::array();
    for (const CompletionItem& completion : completions) {
        Json item = Json::object();
        item.set("label", Json::string(completion.label));
        item.set("kind", Json::integer(completion.kind));
        item.set("detail", Json::string(completion.detail));
        items.push(std::move(item));
    }

    Json result = Json::object();
    result.set("isIncomplete", Json::boolean(false));
    result.set("items", std::move(items));
    respond(id, std::move(result));
}

void Server::semantic_tokens_request(const Json& id, const Json* params) {
    static const Json empty = [] {
        Json result = Json::object();
        result.set("data", Json::array());
        return result;
    }();

    const Json* text_document = field(params, "textDocument");
    const std::string uri = string_field(text_document, "uri");
    if (uri.empty() || !documents_.contains(uri)) {
        respond(id, empty);
        return;
    }

    const auto found = documents_.find(uri);
    const std::vector<Document> documents = gather_documents(project_key(found->second));
    AnalysisSnapshot snapshot = analyze_snapshot(documents);
    if (!snapshot.error.empty()) {
        respond(id, empty);
        return;
    }

    respond(id, semantic_tokens_result(snapshot.compilation, uri));
}

void Server::inlay_hint_request(const Json& id, const Json* params) {
    const Json* text_document = field(params, "textDocument");
    const std::string uri = string_field(text_document, "uri");
    if (uri.empty() || field(params, "range") == nullptr || !documents_.contains(uri)) {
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

    respond(
        id,
        inlay_hints_result(snapshot.compilation, uri, range_field(params), inlay_settings_)
    );
}

void Server::references_request(const Json& id, const Json* params) {
    const Json* text_document = field(params, "textDocument");
    const std::string uri = string_field(text_document, "uri");
    if (uri.empty() || field(params, "position") == nullptr) {
        respond(id, Json::array());
        return;
    }

    const auto found = documents_.find(uri);
    if (found == documents_.end()) {
        respond(id, Json::array());
        return;
    }

    const std::vector<Document> documents = gather_documents(project_key(found->second));
    AnalysisSnapshot snapshot = analyze_snapshot(documents);
    if (!snapshot.error.empty()) {
        respond(id, Json::array());
        return;
    }

    const Json* context = field(params, "context");
    const bool include_declaration = bool_field(context, "includeDeclaration");
    const std::vector<Location> locations =
        references(snapshot.compilation, uri, position_field(params), include_declaration);

    Json result = Json::array();
    for (const Location& location : locations) {
        Json item = Json::object();
        item.set("uri", Json::string(location.uri));
        item.set("range", range_json(location.range));
        result.push(std::move(item));
    }
    respond(id, std::move(result));
}

void Server::rename_request(const Json& id, const Json* params) {
    const Json* text_document = field(params, "textDocument");
    const std::string uri = string_field(text_document, "uri");
    const std::string new_name = string_field(params, "newName");
    if (uri.empty() || new_name.empty() || field(params, "position") == nullptr) {
        respond(id, Json::null());
        return;
    }

    const auto found = documents_.find(uri);
    if (found == documents_.end()) {
        respond(id, Json::null());
        return;
    }

    const std::vector<Document> documents = gather_documents(project_key(found->second));
    AnalysisSnapshot snapshot = analyze_snapshot(documents);
    if (!snapshot.error.empty()) {
        respond(id, Json::null());
        return;
    }

    const std::optional<WorkspaceEdit> edit =
        rename(snapshot.compilation, uri, position_field(params), new_name);
    if (!edit) {
        respond(id, Json::null());
        return;
    }

    respond(id, workspace_edit_json(*edit));
}

void Server::code_action_request(const Json& id, const Json* params) {
    const Json* text_document = field(params, "textDocument");
    const std::string uri = string_field(text_document, "uri");
    if (uri.empty() || field(params, "range") == nullptr || !documents_.contains(uri)) {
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

    driver::check_ownership(snapshot.compilation);
    const std::vector<CodeAction> actions =
        code_actions(snapshot.compilation, documents, uri, range_field(params));

    Json result = Json::array();
    for (const CodeAction& action : actions) {
        Json item = Json::object();
        item.set("title", Json::string(action.title));
        item.set("kind", Json::string("quickfix"));
        item.set("edit", workspace_edit_json(action.edit));
        result.push(std::move(item));
    }
    respond(id, std::move(result));
}

void Server::did_open(const Json* params) {
    const Json* text_document = field(params, "textDocument");
    const std::string uri = string_field(text_document, "uri");
    if (uri.empty()) {
        return;
    }

    Document document;
    document.uri = uri;
    document.text = string_field(text_document, "text");
    document.version = integer_field(text_document, "version");
    documents_[uri] = std::move(document);

    analyze_project(project_key(documents_[uri]));
}

void Server::did_change(const Json* params) {
    const Json* text_document = field(params, "textDocument");
    const std::string uri = string_field(text_document, "uri");
    const auto found = documents_.find(uri);
    if (found == documents_.end()) {
        return;
    }

    const Json* changes = field(params, "contentChanges");
    if (changes != nullptr && changes->is_array()) {
        for (const Json& change : changes->elements()) {
            const Json* text = change.find("text");
            if (text != nullptr && text->is_string()) {
                found->second.text = text->as_string();
            }
        }
    }

    found->second.version = integer_field(text_document, "version", found->second.version);
    analyze_project(project_key(found->second));
}

void Server::did_save(const Json* params) {
    const Json* text_document = field(params, "textDocument");
    const std::string uri = string_field(text_document, "uri");
    const auto found = documents_.find(uri);
    if (found == documents_.end()) {
        return;
    }

    const std::string text = string_field(params, "text");
    if (!text.empty()) {
        found->second.text = text;
    }

    analyze_project(project_key(found->second));
}

void Server::did_close(const Json* params) {
    const Json* text_document = field(params, "textDocument");
    const std::string uri = string_field(text_document, "uri");
    const auto found = documents_.find(uri);
    if (found == documents_.end()) {
        return;
    }

    const std::string key = project_key(found->second);
    documents_.erase(found);
    analyze_project(key);
}

void Server::analyze_project(const std::string& key) {
    const std::vector<Document> documents = gather_documents(key);
    if (documents.empty()) {
        clear_project(key);
        return;
    }

    DocumentAnalysis analysis;
    try {
        analysis = analyze_documents(documents);
    } catch (const std::exception& error) {
        analysis.error = std::string("internal error: ") + error.what();
    } catch (...) {
        analysis.error = "unknown internal error";
    }

    if (!analysis.error.empty()) {
        std::vector<FileDiagnostics> failures;
        failures.reserve(documents.size());
        for (const Document& document : documents) {
            Json items = Json::array();
            items.push(internal_diagnostic(analysis.error));
            failures.push_back(FileDiagnostics{.uri = document.uri, .items = std::move(items)});
        }
        publish_project(key, documents, failures);
        return;
    }

    publish_project(key, documents, analysis.files);
}

std::vector<Document> Server::gather_documents(const std::string& key) const {
    std::vector<Document> documents;
    for (const auto& entry : documents_) {
        if (project_key(entry.second) == key) {
            documents.push_back(entry.second);
        }
    }
    return documents;
}

void Server::publish_project(
    const std::string& key,
    const std::vector<Document>& documents,
    const std::vector<FileDiagnostics>& files
) {
    std::vector<std::string> sent;
    sent.reserve(documents.size() + files.size());

    const auto publish_group =
        [&](const std::string& uri, const Json& items, const Document* document) {
            Json copy = items;
            publish_diagnostics(
                uri,
                std::move(copy),
                document != nullptr ? &document->version : nullptr
            );
            sent.push_back(uri);
        };

    for (const Document& document : documents) {
        Json items = Json::array();
        for (const FileDiagnostics& file : files) {
            if (file.uri == document.uri) {
                items = file.items;
                break;
            }
        }
        publish_group(document.uri, items, &document);
    }

    for (const FileDiagnostics& file : files) {
        if (std::ranges::find(sent, file.uri) != sent.end()) {
            continue;
        }
        if (!file.items.is_array() || file.items.elements().empty()) {
            continue;
        }
        publish_group(file.uri, file.items, nullptr);
    }

    const auto previous = published_.find(key);
    if (previous != published_.end()) {
        for (const std::string& uri : previous->second) {
            if (std::ranges::find(sent, uri) == sent.end()) {
                publish_diagnostics(uri, Json::array(), nullptr);
            }
        }
    }

    published_[key] = std::move(sent);
}

void Server::clear_project(const std::string& key) {
    const auto published = published_.find(key);
    if (published == published_.end()) {
        return;
    }

    for (const std::string& uri : published->second) {
        publish_diagnostics(uri, Json::array(), nullptr);
    }
    published_.erase(published);
}

Json Server::internal_diagnostic(std::string_view message) {
    Json position = Json::object();
    position.set("line", Json::integer(0));
    position.set("character", Json::integer(0));

    Json range = Json::object();
    range.set("start", position);
    range.set("end", position);

    Json item = Json::object();
    item.set("range", std::move(range));
    item.set("severity", Json::integer(1));
    item.set("code", Json::string("E-LSP-INTERNAL"));
    item.set("source", Json::string("mosaic"));
    item.set("message", Json::string(std::string(message)));
    return item;
}

void Server::publish_diagnostics(std::string_view uri, Json items, const std::int64_t* version) {
    Json params = Json::object();
    params.set("uri", Json::string(std::string(uri)));
    params.set("diagnostics", std::move(items));
    if (version != nullptr) {
        params.set("version", Json::integer(*version));
    }
    notify("textDocument/publishDiagnostics", std::move(params));
}

void Server::notify(std::string_view method, Json params) {
    Json message = Json::object();
    message.set("jsonrpc", Json::string("2.0"));
    message.set("method", Json::string(std::string(method)));
    message.set("params", std::move(params));
    write_frame(output_, serialize_json(message));
}

void Server::respond(const Json& id, Json result) {
    Json message = Json::object();
    message.set("jsonrpc", Json::string("2.0"));
    message.set("id", id);
    message.set("result", std::move(result));
    write_frame(output_, serialize_json(message));
}

void Server::respond_error(const Json& id, std::int64_t code, std::string_view message) {
    Json error = Json::object();
    error.set("code", Json::integer(code));
    error.set("message", Json::string(std::string(message)));

    Json response = Json::object();
    response.set("jsonrpc", Json::string("2.0"));
    response.set("id", id);
    response.set("error", std::move(error));
    write_frame(output_, serialize_json(response));
}

int run_stdio() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    Server server(std::cin, std::cout);
    return server.run();
}

}
