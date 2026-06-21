#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "lsp/features/navigation/references.hpp"
#include "lsp/protocol/json.hpp"
#include "lsp/protocol/position.hpp"

namespace mosaic::lsp {

[[nodiscard]] const Json* field(const Json* object, std::string_view name);

[[nodiscard]] std::string
string_field(const Json* object, std::string_view name, std::string fallback = {});

[[nodiscard]] std::int64_t
integer_field(const Json* object, std::string_view name, std::int64_t fallback = 0);

[[nodiscard]] bool bool_field(const Json* object, std::string_view name, bool fallback = false);

[[nodiscard]] Position position_of(const Json* object);

[[nodiscard]] Position position_field(const Json* params);

[[nodiscard]] Range range_field(const Json* params);

[[nodiscard]] Json position_json(const Position& position);

[[nodiscard]] Json range_json(const Range& range);

[[nodiscard]] Json workspace_edit_json(const WorkspaceEdit& edit);

}
