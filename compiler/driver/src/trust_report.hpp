#pragma once

#include <ostream>

#include "interner.hpp"
#include "package/package.hpp"

namespace mosaic::driver {

void report_trust(const sema::Package& package, const base::Interner& interner, std::ostream& out);

}
