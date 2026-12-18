#pragma once

#include <cstddef>

#include "interner.hpp"
#include "package/package.hpp"
#include "types/core/table.hpp"
#include "types/core/typed.hpp"
#include "types/lower/lower.hpp"

namespace mosaic::sema {

[[nodiscard]] bool interface_extends(
    const Package& package,
    const TypeLowerer& lowerer,
    DefId interface,
    DefId target,
    std::size_t depth
);

[[nodiscard]] bool param_has_bound(
    const Package& package,
    const TypeLowerer& lowerer,
    const Typed& typed,
    const TypeNode& param,
    DefId interface,
    std::size_t depth
);

[[nodiscard]] bool type_satisfies_bound(
    const Package& package,
    const base::Interner& interner,
    const TypeLowerer& lowerer,
    const Typed& typed,
    const TypeTable& table,
    TypeRef type,
    DefId interface,
    std::size_t depth
);

[[nodiscard]] bool adt_has_class(const Typed& typed, DefId adt, InterfaceClass wanted);

}
