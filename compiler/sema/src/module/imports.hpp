#pragma once

#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

#include "diagnostics.hpp"
#include "ids.hpp"
#include "interner.hpp"
#include "span.hpp"

namespace mosaic::sema {

class Package;

struct ImportBinding {
    bool is_c = false;
    std::uint32_t id = 0;
    base::Span span;
};

using ImportTable = std::unordered_map<base::Symbol, ImportBinding>;

struct ModuleEdge {
    ModuleId from;
    ModuleId to;
    std::uint32_t unit = 0;
    base::Span span;
};

[[nodiscard]] std::vector<ModuleEdge>
collect_imports(Package& package, base::Interner& interner, base::Diagnostics& diagnostics);

void reject_cycles(
    const Package& package,
    std::span<const ModuleEdge> edges,
    const base::Interner& interner,
    base::Diagnostics& diagnostics
);

}
