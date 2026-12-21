#include "types/adt/state.hpp"

#include "types/core/errors.hpp"

namespace mosaic::sema {

namespace {

const front::Item& item_of(const Package& package, const Def& def) {
    return package.ast(def.unit).items[def.item];
}

}

void apply_state_attributes(
    const Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const Def& def,
    AdtInfo* info,
    bool is_enum
) {
    const front::Ast& ast = package.ast(def.unit);
    const base::FileId file = package.units[def.unit].file;

    for (const front::Attr& attr : ast.attrs[item_of(package, def).attrs]) {
        if (!front::unqualified_attr(ast, attr) || interner.resolve(attr.name) != "state") {
            continue;
        }

        if (!ast.expr_lists[attr.args].empty()) {
            diagnostics.error(type_error::state, file, attr.span, "`@state` takes no arguments");
            continue;
        }

        if (is_enum) {
            diagnostics.error(
                type_error::state,
                file,
                attr.span,
                "`@state` is only supported on `@repr(C)` structs"
            );
            continue;
        }

        if (info == nullptr) {
            continue;
        }

        if (info->is_union) {
            diagnostics.error(
                type_error::state,
                file,
                attr.span,
                "`@state` is not supported on `@repr(union)` structs"
            );
            continue;
        }

        if (info->is_state) {
            diagnostics.error(type_error::state, file, attr.span, "duplicate `@state`");
            continue;
        }

        info->is_state = true;
    }
}

void validate_state_structs(
    const Package& package,
    base::Diagnostics& diagnostics,
    const AdtTable& adts
) {
    std::uint32_t seen = 0;

    for (const AdtInfo& info : adts.all()) {
        if (!info.is_state) {
            continue;
        }
        ++seen;
        if (seen == 1) {
            continue;
        }

        const Def& def = package.defs[info.def];
        diagnostics.error(
            type_error::state,
            package.units[def.unit].file,
            item_of(package, def).span,
            "a package may have only one `@state` struct"
        );
    }
}

}
