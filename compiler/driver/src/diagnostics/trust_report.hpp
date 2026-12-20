#pragma once

#include <ostream>

namespace mosaic::driver {

struct Compilation;

void report_trust(const Compilation& compilation, std::ostream& out);

void report_trust_json(
    const sema::Resolved& resolved,
    const sema::Typed& typed,
    const base::Interner& interner,
    std::ostream& out
);

}
