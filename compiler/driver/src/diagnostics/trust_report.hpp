#pragma once

#include <ostream>

#include "interner.hpp"
#include "package/resolve.hpp"
#include "types/core/typed.hpp"

namespace mosaic::driver {

struct Compilation;

void report_trust(const Compilation& compilation, std::ostream& out);

void report_trust_json(const Compilation& compilation, std::ostream& out);

}
