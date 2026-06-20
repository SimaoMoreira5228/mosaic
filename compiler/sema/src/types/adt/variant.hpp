#pragma once

#include "ids.hpp"
#include "package/package.hpp"
#include "types/adt/adt.hpp"

namespace mosaic::sema {

[[nodiscard]] VariantRef variant_of(const Package& package, const AdtTable& adts, DefId def);

}
