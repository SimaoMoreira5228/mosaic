#include "mcp/server.hpp"

#include <cstdint>
#include <exception>
#include <iostream>
#include <string>
#include <string_view>
#include <utility>

#include "lsp/protocol/json.hpp"
#include "mcp/tools.hpp"

#if !defined(MOSAIC_VERSION)
#define MOSAIC_VERSION "unknown"
#endif

namespace mosaic::mcp {

namespace {

constexpr std::string_view protocol_version = "2025-06-18";
constexpr std::string_view server_name = "mosaic";

using lsp::Json;
using lsp::parse_json;
using lsp::serialize_json;

void write_message(std::ostream& output, const Json& message) {
    output << serialize_json(message) << '\n';
    output.flush();
}

Json make_response(Json id, Json result) {
    Json response = Json::object();
    response.set("jsonrpc", Json::string("2.0"));
    response.set("id", std::move(id));
    response.set("result", std::move(result));
    return response;
}

Json make_error(Json id, std::int64_t code, std::string message) {
    Json error = Json::object();
    error.set("code", Json::integer(code));
    error.set("message", Json::string(std::move(message)));

    Json response = Json::object();
    response.set("jsonrpc", Json::string("2.0"));
    response.set("id", std::move(id));
    response.set("error", std::move(error));
    return response;
}

Json initialize_result() {
    Json tools = Json::object();
    tools.set("listChanged", Json::boolean(false));

    Json capabilities = Json::object();
    capabilities.set("tools", std::move(tools));

    Json server_info = Json::object();
    server_info.set("name", Json::string(std::string(server_name)));
    server_info.set("version", Json::string(MOSAIC_VERSION));

    Json result = Json::object();
    result.set("protocolVersion", Json::string(std::string(protocol_version)));
    result.set("capabilities", std::move(capabilities));
    result.set("serverInfo", std::move(server_info));
    return result;
}

void respond(std::ostream& output, const Json& id, Json result) {
    write_message(output, make_response(id, std::move(result)));
}

void respond_error(std::ostream& output, const Json& id, std::int64_t code, std::string message) {
    write_message(output, make_error(id, code, std::move(message)));
}

void tools_call(std::ostream& output, const Json& id, const Json* params) {
    if (params == nullptr || !params->is_object()) {
        respond_error(output, id, -32602, "tools/call needs an object in 'params'");
        return;
    }

    const Json* name = params->find("name");
    if (name == nullptr || !name->is_string()) {
        respond_error(output, id, -32602, "tools/call needs a string 'name'");
        return;
    }

    std::expected<ToolResult, std::string> result =
        call_tool(name->as_string(), params->find("arguments"));
    if (!result) {
        respond_error(output, id, -32602, result.error());
        return;
    }

    Json text = Json::object();
    text.set("type", Json::string("text"));
    text.set("text", Json::string(std::move(result->text)));

    Json content = Json::array();
    content.push(std::move(text));

    Json call_result = Json::object();
    call_result.set("content", std::move(content));
    call_result.set("isError", Json::boolean(result->is_error));
    respond(output, id, std::move(call_result));
}

void handle_request(
    std::ostream& output,
    std::string_view method,
    const Json& id,
    const Json* params
) {
    if (method == "initialize") {
        respond(output, id, initialize_result());
        return;
    }
    if (method == "ping") {
        respond(output, id, Json::object());
        return;
    }
    if (method == "tools/list") {
        Json result = Json::object();
        result.set("tools", tools_list());
        respond(output, id, std::move(result));
        return;
    }
    if (method == "tools/call") {
        tools_call(output, id, params);
        return;
    }
    respond_error(output, id, -32601, "Method not found: " + std::string(method));
}

void handle_message(std::ostream& output, const Json& message) {
    if (!message.is_object()) {
        respond_error(output, Json::null(), -32600, "Invalid Request");
        return;
    }

    const Json* method = message.find("method");
    const Json* id = message.find("id");

    if (method == nullptr) {
        const bool is_response =
            message.find("result") != nullptr || message.find("error") != nullptr;
        if (is_response) {
            return;
        }
        respond_error(
            output,
            id != nullptr ? *id : Json::null(),
            -32600,
            "Invalid Request: missing 'method'"
        );
        return;
    }

    if (!method->is_string()) {
        respond_error(
            output,
            id != nullptr ? *id : Json::null(),
            -32600,
            "Invalid Request: 'method' must be a string"
        );
        return;
    }

    if (id == nullptr) {
        return;
    }

    handle_request(output, method->as_string(), *id, message.find("params"));
}

}

int run_stdio() {
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    std::string line;
    while (std::getline(std::cin, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }

        const std::size_t start = line.find_first_not_of(" \t");
        if (start == std::string::npos) {
            continue;
        }

        const std::expected<Json, std::string> parsed =
            parse_json(std::string_view(line).substr(start));
        if (!parsed) {
            respond_error(std::cout, Json::null(), -32700, "Parse error: " + parsed.error());
            continue;
        }

        try {
            handle_message(std::cout, *parsed);
        } catch (const std::exception& error) {
            respond_error(
                std::cout,
                Json::null(),
                -32603,
                std::string("Internal error: ") + error.what()
            );
        } catch (...) {
            respond_error(std::cout, Json::null(), -32603, "Internal error");
        }
    }

    return 0;
}

}
