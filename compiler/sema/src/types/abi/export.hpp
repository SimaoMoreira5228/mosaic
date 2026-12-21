#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "ast/ast.hpp"
#include "def/def.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/package.hpp"
#include "span.hpp"
#include "types/core/typed.hpp"

namespace mosaic::sema {

struct ExportSite {
    DefId def;
    base::Span span;
};

void validate_exports(
    const Package& package,
    const Typed& typed,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    std::span<const ExportSite> sites,
    bool aggregate_abi_conformant = true
);

[[nodiscard]] std::optional<std::string> export_symbol(
    const Package& package,
    base::Diagnostics& diagnostics,
    const front::Ast& ast,
    const front::Attr& attr,
    const Def& def
);

}
