#include "types/adt/arena.hpp"

#include "types/core/errors.hpp"

namespace mosaic::sema {

void apply_arena_attribute(
    const Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const Def& def,
    AdtInfo* info
) {
    const front::Ast& ast = package.ast(def.unit);
    const base::FileId file = package.units[def.unit].file;
    const front::Item& item = ast.items[def.item];

    for (const front::Attr& attr : ast.attrs[item.attrs]) {
        if (!front::unqualified_attr(ast, attr) || interner.resolve(attr.name) != "arena") {
            continue;
        }

        if (!ast.expr_lists[attr.args].empty()) {
            diagnostics.error(type_error::arena, file, attr.span, "`@arena` takes no arguments");
            continue;
        }

        if (info != nullptr) {
            info->is_arena = true;
        }
    }
}

}
