#pragma once

#include "interner.hpp"
#include "package/package.hpp"
#include "types/core/typed.hpp"

namespace mosaic::mir {

struct Env {
    const sema::Package& package;
    const sema::Typed& typed;
    const base::Interner& interner;
};

}
