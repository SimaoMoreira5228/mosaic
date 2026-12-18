#include <variant>

#include "check/body/checker.hpp"
#include "types/core/bounds.hpp"

namespace mosaic::sema {

bool BodyChecker::param_has_bound(const TypeNode& param, DefId interface, std::size_t depth) {
    return sema::param_has_bound(package_, ctx_.lowerer, ctx_.typed, param, interface, depth);
}

bool BodyChecker::satisfies(
    const TypeTable& table,
    TypeRef type,
    DefId interface,
    std::size_t depth
) {
    return type_satisfies_bound(
        package_,
        ctx_.interner,
        ctx_.lowerer,
        ctx_.typed,
        table,
        type,
        interface,
        depth
    );
}

bool BodyChecker::has_class(TypeRef type, InterfaceClass wanted) {
    const TypeRef resolved = infer_.resolve(type);
    const TypeNode node = types_.node(resolved);

    if (node.kind == TypeKind::Param) {
        if (node.b == builtin_unit) {
            return true;
        }

        const front::Ast& owner = package_.ast(node.b);
        const front::List<front::GenericParam> one{.start = node.a, .count = 1};
        const front::GenericParam& generic = owner.generic_params[one][0];

        for (const front::TypeId bound : owner.type_lists[generic.bounds]) {
            const InterfaceClass have =
                ctx_.typed.prelude.interface_of(ctx_.lowerer.bound_def(node.b, bound));
            const bool implied = wanted == InterfaceClass::Eq && have == InterfaceClass::Ordered;
            if (have == wanted || implied) {
                return true;
            }
        }
        return false;
    }

    return node.kind == TypeKind::Adt && adt_has_class(DefId{node.a}, wanted);
}

bool BodyChecker::adt_has_class(DefId adt, InterfaceClass wanted) const {
    return sema::adt_has_class(ctx_.typed, adt, wanted);
}

}
