#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "ast/ast.hpp"
#include "ast/ids.hpp"
#include "resolve/resolution.hpp"
#include "run/pipeline.hpp"
#include "source_map.hpp"
#include "span.hpp"
#include "types/core/typed.hpp"

namespace mosaic::lsp {

struct UnitContext {
    std::uint32_t unit = 0;
    const front::Ast* ast = nullptr;
    const sema::UnitResolution* resolution = nullptr;
    const sema::UnitTypes* types = nullptr;
    base::FileId file;
};

[[nodiscard]] std::string canonical_path(std::string_view path);

[[nodiscard]] std::optional<UnitContext>
find_unit(const driver::Compilation& compilation, std::string_view document_uri);

[[nodiscard]] std::optional<front::ItemId> find_item(const front::Ast& ast, std::uint32_t offset);

[[nodiscard]] std::optional<std::uint32_t>
local_index(const UnitContext& context, base::Span span, const sema::Resolution& resolution);

[[nodiscard]] std::string show_type(const driver::Compilation& compilation, sema::TypeRef type);

[[nodiscard]] std::string signature(const driver::Compilation& compilation, sema::DefId def_id);

[[nodiscard]] std::string describe_def(const driver::Compilation& compilation, sema::DefId def_id);

struct SymbolSafety {
    bool imported_c = false;
    bool is_unsafe = false;
    std::string trust;
};

[[nodiscard]] std::optional<SymbolSafety>
symbol_safety(const driver::Compilation& compilation, sema::DefId def_id);

[[nodiscard]] std::string doc_comment(const driver::Compilation& compilation, sema::DefId def_id);

[[nodiscard]] sema::TypeRef peel_references(const sema::TypeTable& types, sema::TypeRef type);

}
