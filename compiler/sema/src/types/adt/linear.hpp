#pragma once

#include "def/def.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/package.hpp"
#include "types/adt/adt.hpp"
#include "types/core/table.hpp"
#include "types/core/typed.hpp"
#include "types/lower/lower.hpp"

namespace mosaic::sema {

void apply_linear_attribute(
    const Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const Def& def,
    AdtInfo* info
);

void mark_linear_params(
    const Resolved& resolved,
    const TypeLowerer& lowerer,
    base::Diagnostics& diagnostics,
    Typed& typed
);

void validate_linear_types(
    const Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const Typed& typed
);

[[nodiscard]] bool is_linear_type(const Typed& typed, const TypeTable& types, TypeRef type);

[[nodiscard]] bool adt_definition_is_linear(const Typed& typed, const AdtInfo& info);

[[nodiscard]] bool has_linear_types(const Typed& typed);

}
