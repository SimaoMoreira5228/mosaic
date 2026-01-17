#include <cstdint>
#include <format>
#include <variant>

#include "package/package.hpp"
#include "report/report.hpp"
#include "symbols/collect.hpp"

namespace mosaic::sema {

namespace {

bool converts_from(
    const front::Ast& ast,
    const front::ExtendItem& extend,
    const base::Interner& interner
) {
    for (const front::TypeId conform : ast.type_lists[extend.conforms]) {
        const auto* path = std::get_if<front::PathType>(&ast.types[conform].data);
        if (path == nullptr || path->segments.empty()) {
            continue;
        }

        const auto segments = ast.symbol_lists[path->segments];
        if (interner.resolve(segments.back()) == "From") {
            return true;
        }
    }
    return false;
}

void attach_method(
    Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    DefId target,
    DefId method,
    bool conversion
) {
    const Def& def = package.defs[method];
    const DefId first = package.members.insert(target, def.name, method);
    if (!first.valid()) {
        return;
    }

    const Def& existing = package.defs[first];
    if (conversion && interner.resolve(def.name) == "from" &&
        interner.resolve(existing.name) == "from") {
        return;
    }

    report_duplicate(
        diagnostics,
        std::format(
            "`{}` is already defined in `{}`",
            interner.resolve(def.name),
            interner.resolve(package.defs[target].name)
        ),
        Site{.file = package.units[def.unit].file, .span = def.span},
        Site{.file = package.units[existing.unit].file, .span = existing.span}
    );
}

}

void attach_extensions(
    Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics
) {
    for (std::uint32_t unit = 0; unit < package.units.size(); ++unit) {
        const front::Ast& ast = package.ast(unit);

        for (const front::ItemId id : ast.item_lists[ast.module.items]) {
            const auto* extend = std::get_if<front::ExtendItem>(&ast.items[id].data);
            if (extend == nullptr) {
                continue;
            }

            const DefId target = package.find_type_def(unit, extend->target);
            if (!target.valid()) {
                continue;
            }

            package.defs[package.item_def(unit, id)].parent = target;
            const bool conversion = converts_from(ast, *extend, interner);

            for (const front::ItemId method : ast.item_lists[extend->methods]) {
                const DefId def = package.item_def(unit, method);
                if (def.valid()) {
                    attach_method(package, interner, diagnostics, target, def, conversion);
                }
            }
        }
    }
}

}
