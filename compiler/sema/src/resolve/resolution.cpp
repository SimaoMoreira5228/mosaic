#include "resolve/resolution.hpp"

namespace mosaic::sema {

void UnitResolution::prepare(const front::Ast& ast) {
    exprs.assign(ast.exprs.size(), Resolution{});
    types.assign(ast.types.size(), Resolution{});
    patterns.assign(ast.patterns.size(), Resolution{});
    field_inits.assign(ast.field_inits.size(), Resolution{});
    field_patterns.assign(ast.field_patterns.size(), Resolution{});
    bodies.assign(ast.items.size(), LocalRange{});
    locals.clear();
}

}
