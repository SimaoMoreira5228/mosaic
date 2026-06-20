#pragma once

#include <optional>

#include "ast/ast.hpp"
#include "diagnostics.hpp"
#include "types/core/sig.hpp"

namespace mosaic::sema {

[[nodiscard]] std::optional<BitfieldAccess> decode_bitfield(
    const front::Ast& ast,
    base::Diagnostics& diagnostics,
    base::FileId file,
    const front::Attr& attr,
    bool has_body
);

}
