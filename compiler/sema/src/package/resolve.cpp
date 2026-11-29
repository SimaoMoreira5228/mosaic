#include "package/resolve.hpp"

#include <cstddef>
#include <cstdint>

#include "module/imports.hpp"
#include "resolve/item/resolver.hpp"
#include "symbols/collect.hpp"

namespace mosaic::sema {

namespace {

std::size_t count_defs(std::span<const Unit> units) {
    std::size_t count = 0;

    for (const Unit& unit : units) {
        count += unit.ast->items.size() + unit.ast->variants.size();
    }

    return count;
}

}

Resolved resolve_package(
    std::span<const Unit> units,
    const base::SourceMap& sources,
    base::Interner& interner,
    base::Diagnostics& diagnostics
) {
    Resolved resolved;
    Package& package = resolved.package;

    package.units.assign(units.begin(), units.end());
    package.names = Names{
        .it = interner.intern("it"),
        .self_type = interner.intern("Self"),
        .self_value = interner.intern("self"),
        .fn_bound = interner.intern("Fn"),
        .fn_once_bound = interner.intern("FnOnce"),
    };

    package.defs.reserve(count_defs(units) + 128);
    package.builtins.declare(package.defs, interner, package.members);
    package.unit_modules = assign_modules(units, sources, interner, diagnostics, package.modules);
    package.item_defs.assign(units.size(), {});

    collect_symbols(package, interner, diagnostics);

    const std::vector<ModuleEdge> edges = collect_imports(package, interner, diagnostics);
    reject_cycles(package, edges, interner, diagnostics);
    attach_extensions(package, interner, diagnostics);

    resolved.units.reserve(units.size());
    for (std::uint32_t unit = 0; unit < units.size(); ++unit) {
        resolved.units.push_back(resolve_unit(package, unit, interner, diagnostics));
    }

    return resolved;
}

}
