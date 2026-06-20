#pragma once

#include "interner.hpp"
#include "package/package.hpp"
#include "types/core/typed.hpp"

namespace mosaic::sema {

void collect_builtin_variants(Typed& typed, const Package& package, const base::Interner& interner);

void collect_builtin_adts(Typed& typed, const Package& package, const base::Interner& interner);

}
