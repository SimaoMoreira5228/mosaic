#include "mcp/tools.hpp"

#include <optional>
#include <sstream>
#include <utility>
#include <vector>

#include "c/analyze/c_analyze.hpp"
#include "commands.hpp"
#include "diagnostics/explain.hpp"
#include "diagnostics/trust_report.hpp"
#include "lsp/features/navigation/workspace_symbols.hpp"
#include "lsp/protocol/json.hpp"
#include "run/pipeline.hpp"

namespace mosaic::mcp {

namespace {

lsp::Json string_schema() {
    lsp::Json schema = lsp::Json::object();
    schema.set("type", lsp::Json::string("string"));
    return schema;
}

lsp::Json paths_schema() {
    lsp::Json items = string_schema();
    lsp::Json schema = lsp::Json::object();
    schema.set("type", lsp::Json::string("array"));
    schema.set("items", std::move(items));
    schema.set("minItems", lsp::Json::integer(1));
    return schema;
}

lsp::Json paths_required() {
    lsp::Json required = lsp::Json::array();
    required.push(lsp::Json::string("paths"));
    return required;
}

lsp::Json check_schema() {
    lsp::Json properties = lsp::Json::object();
    properties.set("paths", paths_schema());
    properties.set("target", string_schema());
    properties.set("sysroot", string_schema());

    lsp::Json schema = lsp::Json::object();
    schema.set("type", lsp::Json::string("object"));
    schema.set("properties", std::move(properties));
    schema.set("required", paths_required());
    schema.set("additionalProperties", lsp::Json::boolean(false));
    return schema;
}

lsp::Json explain_schema() {
    lsp::Json properties = lsp::Json::object();
    properties.set("code", string_schema());

    lsp::Json required = lsp::Json::array();
    required.push(lsp::Json::string("code"));

    lsp::Json schema = lsp::Json::object();
    schema.set("type", lsp::Json::string("object"));
    schema.set("properties", std::move(properties));
    schema.set("required", std::move(required));
    schema.set("additionalProperties", lsp::Json::boolean(false));
    return schema;
}

lsp::Json c_analyze_schema() {
    lsp::Json properties = lsp::Json::object();
    properties.set("paths", paths_schema());
    properties.set("compdb", string_schema());

    lsp::Json schema = lsp::Json::object();
    schema.set("type", lsp::Json::string("object"));
    schema.set("properties", std::move(properties));
    schema.set("additionalProperties", lsp::Json::boolean(false));
    return schema;
}

lsp::Json symbol_schema() {
    lsp::Json properties = lsp::Json::object();
    properties.set("query", string_schema());
    properties.set("paths", paths_schema());
    properties.set("target", string_schema());
    properties.set("sysroot", string_schema());

    lsp::Json required = lsp::Json::array();
    required.push(lsp::Json::string("query"));
    required.push(lsp::Json::string("paths"));

    lsp::Json schema = lsp::Json::object();
    schema.set("type", lsp::Json::string("object"));
    schema.set("properties", std::move(properties));
    schema.set("required", std::move(required));
    schema.set("additionalProperties", lsp::Json::boolean(false));
    return schema;
}

lsp::Json trust_report_schema() {
    lsp::Json properties = lsp::Json::object();
    properties.set("paths", paths_schema());
    properties.set("target", string_schema());
    properties.set("sysroot", string_schema());

    lsp::Json schema = lsp::Json::object();
    schema.set("type", lsp::Json::string("object"));
    schema.set("properties", std::move(properties));
    schema.set("required", paths_required());
    schema.set("additionalProperties", lsp::Json::boolean(false));
    return schema;
}

lsp::Json make_tool(std::string name, std::string description, lsp::Json schema) {
    lsp::Json tool = lsp::Json::object();
    tool.set("name", lsp::Json::string(std::move(name)));
    tool.set("description", lsp::Json::string(std::move(description)));
    tool.set("inputSchema", std::move(schema));
    return tool;
}

lsp::Json make_tools() {
    lsp::Json tools = lsp::Json::array();
    tools.push(make_tool(
        "check",
        "Type-check Mosaic sources and return the JSON diagnostics payload.",
        check_schema()
    ));
    tools.push(make_tool(
        "explain",
        "Return the long-form explanation for a Mosaic diagnostic code.",
        explain_schema()
    ));
    tools.push(make_tool(
        "c_analyze",
        "Run the C analyzer over C sources or a compilation database and return its JSON summary.",
        c_analyze_schema()
    ));
    tools.push(make_tool(
        "symbol",
        "Look up named Mosaic symbols in checked sources and return their definitions as JSON.",
        symbol_schema()
    ));
    tools.push(make_tool(
        "trust_report",
        "Return the per-module unsafe-primitive trust report for checked Mosaic sources as JSON.",
        trust_report_schema()
    ));
    return tools;
}

std::expected<std::vector<std::string>, std::string> paths_argument(const lsp::Json* arguments) {
    if (arguments == nullptr || !arguments->is_object()) {
        return std::unexpected("missing 'paths' array");
    }

    const lsp::Json* paths = arguments->find("paths");
    if (paths == nullptr || !paths->is_array() || paths->elements().empty()) {
        return std::unexpected("'paths' must be a non-empty array of strings");
    }

    std::vector<std::string> result;
    result.reserve(paths->elements().size());
    for (const lsp::Json& element : paths->elements()) {
        if (!element.is_string()) {
            return std::unexpected("'paths' must be a non-empty array of strings");
        }
        result.push_back(element.as_string());
    }
    return result;
}

std::expected<std::string, std::string>
optional_string_argument(const lsp::Json* arguments, std::string_view key) {
    if (arguments == nullptr || !arguments->is_object()) {
        return std::string();
    }

    const lsp::Json* value = arguments->find(key);
    if (value == nullptr) {
        return std::string();
    }
    if (!value->is_string()) {
        return std::unexpected("'" + std::string(key) + "' must be a string");
    }
    return value->as_string();
}

std::expected<ToolResult, std::string> check_tool(const lsp::Json* arguments) {
    const std::expected<std::vector<std::string>, std::string> paths = paths_argument(arguments);
    if (!paths) {
        return std::unexpected(paths.error());
    }

    const std::expected<std::string, std::string> target =
        optional_string_argument(arguments, "target");
    if (!target) {
        return std::unexpected(target.error());
    }

    const std::expected<std::string, std::string> sysroot =
        optional_string_argument(arguments, "sysroot");
    if (!sysroot) {
        return std::unexpected(sysroot.error());
    }

    driver::CheckReport report =
        driver::check_report(*paths, driver::MirMode{.ownership = true}, *target, *sysroot);
    return ToolResult{
        .is_error = report.status != driver::exit_ok,
        .text = std::move(report.json),
    };
}

std::expected<ToolResult, std::string> explain_tool(const lsp::Json* arguments) {
    if (arguments == nullptr || !arguments->is_object()) {
        return std::unexpected("missing 'code' string");
    }

    const lsp::Json* code = arguments->find("code");
    if (code == nullptr || !code->is_string() || code->as_string().empty()) {
        return std::unexpected("'code' must be a non-empty string");
    }

    std::optional<std::string> text = driver::explain_text(code->as_string());
    if (!text) {
        return std::unexpected("unknown diagnostic code '" + code->as_string() + "'");
    }
    return ToolResult{.text = std::move(*text)};
}

std::expected<ToolResult, std::string> symbol_tool(const lsp::Json* arguments) {
    if (arguments == nullptr || !arguments->is_object()) {
        return std::unexpected("symbol needs a 'query' string and 'paths' array");
    }

    std::string query;
    if (const lsp::Json* value = arguments->find("query"); value != nullptr && value->is_string()) {
        query = value->as_string();
    } else if (
        const lsp::Json* name = arguments->find("name"); name != nullptr && name->is_string()
    ) {
        query = name->as_string();
    }
    if (query.empty()) {
        return std::unexpected("'query' must be a non-empty string");
    }

    std::vector<std::string> paths;
    if (const lsp::Json* value = arguments->find("path");
        value != nullptr && value->is_string() && !value->as_string().empty()) {
        paths.push_back(value->as_string());
    } else {
        const std::expected<std::vector<std::string>, std::string> parsed =
            paths_argument(arguments);
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        paths = *parsed;
    }

    const std::expected<std::string, std::string> target =
        optional_string_argument(arguments, "target");
    if (!target) {
        return std::unexpected(target.error());
    }
    const std::expected<std::string, std::string> sysroot =
        optional_string_argument(arguments, "sysroot");
    if (!sysroot) {
        return std::unexpected(sysroot.error());
    }

    driver::Compilation compilation;
    compilation.target = *target;
    compilation.sysroot = *sysroot;
    if (!driver::analyze(compilation, paths)) {
        return ToolResult{.is_error = true, .text = "error: could not analyze inputs"};
    }

    lsp::Json result = lsp::Json::object();
    result.set("query", lsp::Json::string(query));
    result.set("symbols", lsp::workspace_symbols_result(compilation, query));
    result.set(
        "errors",
        lsp::Json::integer(static_cast<std::int64_t>(compilation.diagnostics.error_count()))
    );
    return ToolResult{
        .is_error = compilation.diagnostics.has_errors(),
        .text = lsp::serialize_json(result) + "\n",
    };
}

std::expected<ToolResult, std::string> trust_report_tool(const lsp::Json* arguments) {
    const std::expected<std::vector<std::string>, std::string> paths = paths_argument(arguments);
    if (!paths) {
        return std::unexpected(paths.error());
    }
    const std::expected<std::string, std::string> target =
        optional_string_argument(arguments, "target");
    if (!target) {
        return std::unexpected(target.error());
    }
    const std::expected<std::string, std::string> sysroot =
        optional_string_argument(arguments, "sysroot");
    if (!sysroot) {
        return std::unexpected(sysroot.error());
    }

    driver::Compilation compilation;
    compilation.target = *target;
    compilation.sysroot = *sysroot;
    if (!driver::analyze(compilation, *paths)) {
        return ToolResult{.is_error = true, .text = "error: could not analyze inputs"};
    }

    std::ostringstream json;
    driver::report_trust_json(compilation.resolved, compilation.typed, compilation.interner, json);
    const std::expected<lsp::Json, std::string> parsed = lsp::parse_json(json.str());
    if (!parsed) {
        return ToolResult{.is_error = true, .text = "error: invalid trust report"};
    }

    std::ostringstream text;
    driver::report_trust(compilation.resolved, compilation.typed, compilation.interner, text);
    lsp::Json result = *parsed;
    result.set("report", lsp::Json::string(text.str()));
    return ToolResult{
        .is_error = compilation.diagnostics.has_errors(),
        .text = lsp::serialize_json(result) + "\n",
    };
}

std::expected<ToolResult, std::string> c_analyze_tool(const lsp::Json* arguments) {
    std::vector<std::string> command;
    command.emplace_back("--format=json");

    const lsp::Json* paths = nullptr;
    const lsp::Json* compdb = nullptr;
    if (arguments != nullptr && arguments->is_object()) {
        paths = arguments->find("paths");
        compdb = arguments->find("compdb");
    }

    const bool has_paths = paths != nullptr && paths->is_array() && !paths->elements().empty();
    if (compdb != nullptr && has_paths) {
        return std::unexpected("c_analyze takes either 'paths' or 'compdb', not both");
    }

    if (compdb != nullptr) {
        if (!compdb->is_string() || compdb->as_string().empty()) {
            return std::unexpected("'compdb' must be a non-empty string");
        }
        command.emplace_back("--compdb");
        command.push_back(compdb->as_string());
    } else {
        const std::expected<std::vector<std::string>, std::string> parsed_paths =
            paths_argument(arguments);
        if (!parsed_paths) {
            return std::unexpected(parsed_paths.error());
        }
        for (const std::string& path : *parsed_paths) {
            command.push_back(path);
        }
    }

    std::ostringstream output;
    const int status = driver::c_analyze_command(command, output);
    return ToolResult{
        .is_error = status != driver::exit_ok,
        .text = output.str(),
    };
}

}

const lsp::Json& tools_list() {
    static const lsp::Json tools = make_tools();
    return tools;
}

std::expected<ToolResult, std::string>
call_tool(std::string_view name, const lsp::Json* arguments) {
    if (name == "check") {
        return check_tool(arguments);
    }
    if (name == "explain") {
        return explain_tool(arguments);
    }
    if (name == "c_analyze") {
        return c_analyze_tool(arguments);
    }
    if (name == "symbol") {
        return symbol_tool(arguments);
    }
    if (name == "trust_report") {
        return trust_report_tool(arguments);
    }
    return std::unexpected("unknown tool '" + std::string(name) + "'");
}

}
