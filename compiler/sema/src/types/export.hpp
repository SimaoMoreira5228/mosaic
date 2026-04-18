#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include "ast/ast.hpp"
#include "def/def.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/package.hpp"
#include "span.hpp"
#include "types/typed.hpp"

namespace mosaic::sema {

struct ExportName {
    std::string symbol;
    std::uint32_t unit = 0;
    base::Span span;
};

[[nodiscard]] bool exportable_type(
    const Typed& typed,
    const Package& package,
    const base::Interner& interner,
    TypeRef type,
    bool behind_pointer,
    std::string& why
);

[[nodiscard]] std::optional<std::string> export_symbol(
    const Package& package,
    base::Diagnostics& diagnostics,
    const front::Ast& ast,
    const front::Attr& attr,
    const Def& def
);

}
