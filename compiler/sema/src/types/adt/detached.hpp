#pragma once

#include <optional>
#include <string>

#include "def/def.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/package.hpp"
#include "types/core/table.hpp"
#include "types/core/typed.hpp"
#include "types/lower/lower.hpp"

namespace mosaic::sema {

struct DetachedIssue {
    std::string path;
    std::string reason;
};

void apply_confined_attribute(
    const Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const Def& def,
    AdtInfo* info
);

[[nodiscard]] std::optional<DetachedIssue> not_detached_reason(
    const Package& package,
    const base::Interner& interner,
    const TypeLowerer& lowerer,
    const Typed& typed,
    const TypeTable& types,
    TypeRef type
);

[[nodiscard]] bool is_detached_type(
    const Package& package,
    const base::Interner& interner,
    const TypeLowerer& lowerer,
    const Typed& typed,
    const TypeTable& types,
    TypeRef type
);

}
