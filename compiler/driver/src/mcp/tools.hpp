#pragma once

#include <expected>
#include <string>
#include <string_view>

#include "lsp/protocol/json.hpp"

namespace mosaic::mcp {

struct ToolResult {
    bool is_error = false;
    std::string text;
};

[[nodiscard]] const lsp::Json& tools_list();

[[nodiscard]] std::expected<ToolResult, std::string>
call_tool(std::string_view name, const lsp::Json* arguments);

}
