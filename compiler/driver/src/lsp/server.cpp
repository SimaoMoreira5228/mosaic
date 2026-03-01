#include "lsp/server.hpp"

#include <algorithm>
#include <exception>
#include <iostream>
#include <utility>

#include "lsp/framing.hpp"

namespace mosaic::lsp {

namespace {

const Json* field(const Json* object, std::string_view name) {
    return object != nullptr ? object->find(name) : nullptr;
}

std::string string_field(const Json* object, std::string_view name, std::string fallback = {}) {
    const Json* value = field(object, name);
    if (value == nullptr || !value->is_string()) {
        return fallback;
    }
    return value->as_string();
}

std::int64_t integer_field(const Json* object, std::string_view name, std::int64_t fallback = 0) {
    const Json* value = field(object, name);
    if (value == nullptr || !value->is_number()) {
        return fallback;
    }
    return value->as_integer(fallback);
}

}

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

void Server::handle_request(std::string_view method, const Json& id, const Json*) {
    if (method == "initialize") {
        initialize(id);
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
}

void Server::initialize(const Json& id) {
    Json sync = Json::object();
    sync.set("openClose", Json::boolean(true));
    sync.set("change", Json::integer(1));
    sync.set("save", Json::boolean(true));

    Json capabilities = Json::object();
    capabilities.set("textDocumentSync", std::move(sync));
    capabilities.set("positionEncoding", Json::string("utf-16"));

    Json info = Json::object();
    info.set("name", Json::string("mosaic"));
    info.set("version", Json::string("0.1.0"));

    Json result = Json::object();
    result.set("capabilities", std::move(capabilities));
    result.set("serverInfo", std::move(info));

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

    analyze_and_publish(documents_[uri]);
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
    analyze_and_publish(found->second);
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

    analyze_and_publish(found->second);
}

void Server::did_close(const Json* params) {
    const Json* text_document = field(params, "textDocument");
    const std::string uri = string_field(text_document, "uri");
    const auto found = documents_.find(uri);
    if (found == documents_.end()) {
        return;
    }

    const auto published = published_.find(uri);
    if (published != published_.end()) {
        for (const std::string& path : published->second) {
            publish_diagnostics(path, Json::array(), nullptr);
        }
    }

    published_.erase(uri);
    documents_.erase(found);
}

void Server::analyze_and_publish(const Document& document) {
    DocumentAnalysis analysis;
    try {
        analysis = analyze_document(document);
    } catch (const std::exception& error) {
        publish_internal_error(document, error.what());
        return;
    } catch (...) {
        publish_internal_error(document, "unknown internal error");
        return;
    }

    if (!analysis.error.empty()) {
        publish_internal_error(document, analysis.error);
        return;
    }

    publish(document, analysis.files);
}

void Server::publish(const Document& document, const std::vector<FileDiagnostics>& files) {
    std::vector<std::string> sent;
    bool document_sent = false;

    for (const FileDiagnostics& file : files) {
        const bool is_document = file.uri == document.uri;
        publish_diagnostics(file.uri, file.items, is_document ? &document.version : nullptr);
        document_sent = document_sent || is_document;
        sent.push_back(file.uri);
    }

    if (!document_sent) {
        publish_diagnostics(document.uri, Json::array(), &document.version);
        sent.push_back(document.uri);
    }

    const auto previous = published_.find(document.uri);
    if (previous != published_.end()) {
        for (const std::string& uri : previous->second) {
            if (std::ranges::find(sent, uri) == sent.end()) {
                publish_diagnostics(uri, Json::array(), nullptr);
            }
        }
    }

    published_[document.uri] = std::move(sent);
}

void Server::publish_internal_error(const Document& document, std::string_view message) {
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

    Json items = Json::array();
    items.push(std::move(item));

    std::vector<FileDiagnostics> files;
    files.push_back(FileDiagnostics{.uri = document.uri, .items = std::move(items)});
    publish(document, files);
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
