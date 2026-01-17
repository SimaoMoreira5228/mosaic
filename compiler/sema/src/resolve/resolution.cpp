#include "resolve/resolution.hpp"

#include <algorithm>
#include <functional>

namespace mosaic::sema {

void UnitResolution::prepare(const front::Ast& ast) {
    exprs.assign(ast.exprs.size(), Resolution{});
    types.assign(ast.types.size(), Resolution{});
    patterns.assign(ast.patterns.size(), Resolution{});
    field_inits.assign(ast.field_inits.size(), Resolution{});
    field_patterns.assign(ast.field_patterns.size(), Resolution{});
    bodies.assign(ast.items.size(), LocalRange{});
    locals.clear();
    closures.clear();
}

void UnitResolution::sort_closures() {
    std::ranges::sort(closures, [](const ClosureScope& lhs, const ClosureScope& rhs) {
        return lhs.expr < rhs.expr;
    });
}

const ClosureScope* UnitResolution::closure_scope(front::ExprId expr) const {
    const auto found =
        std::ranges::lower_bound(closures, expr, std::less<>{}, [](const ClosureScope& scope) {
            return scope.expr;
        });
    return found != closures.end() && found->expr == expr ? &*found : nullptr;
}

}
