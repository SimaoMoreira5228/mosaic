#pragma once

#include <string_view>

#include "ast/ast.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"

namespace mosaic::sema {

[[nodiscard]] std::string_view deprecated_member_reason(
    const front::Ast& ast,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    base::FileId file,
    front::List<front::Attr> attrs,
    std::string_view owner
);

}
