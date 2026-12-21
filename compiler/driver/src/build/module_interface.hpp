#pragma once

#include <span>
#include <string_view>

#include "ast/ast.hpp"
#include "interner.hpp"

namespace mosaic::driver {

struct ModuleContext;
struct ModuleSummary;

[[nodiscard]] std::string hash_module_tokens(std::string_view text);

void fill_module_metadata(
    const ModuleContext& context,
    ModuleSummary& summary,
    std::string_view source_path,
    std::string_view source_text,
    const front::Ast& ast,
    const base::Interner& interner,
    std::span<const std::string> meta_dependencies
);

}
