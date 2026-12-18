#include "types/core/bounds.hpp"

#include <variant>

#include "ast/ast.hpp"
#include "types/adt/detached.hpp"
#include "types/adt/linear.hpp"

namespace mosaic::sema {

namespace {

constexpr std::size_t max_bound_depth = 8;

bool primitive_has_class(TypeKind kind, InterfaceClass wanted) {
    switch (wanted) {
    case InterfaceClass::Copy:
        return kind != TypeKind::String && kind != TypeKind::Never;
    case InterfaceClass::Eq:
        return kind != TypeKind::Void && kind != TypeKind::Never;
    case InterfaceClass::Ordered:
        return is_numeric(kind) || kind == TypeKind::Char || kind == TypeKind::StringView ||
            kind == TypeKind::String || kind == TypeKind::ByteView;
    case InterfaceClass::Arithmetic:
        return is_numeric(kind);
    case InterfaceClass::Opaque:
    case InterfaceClass::Linear:
        return true;
    case InterfaceClass::Detached:
    case InterfaceClass::None:
        return false;
    }
    return false;
}

}

bool interface_extends(
    const Package& package,
    const TypeLowerer& lowerer,
    DefId interface,
    DefId target,
    std::size_t depth
) {
    if (depth >= max_bound_depth || !interface.valid()) {
        return false;
    }

    const Def& def = package.defs[interface];
    if (def.kind != DefKind::Interface) {
        return false;
    }

    const front::Ast& owner = package.ast(def.unit);
    const auto& decl = std::get<front::InterfaceItem>(owner.items[def.item].data);

    for (const front::TypeId bound : owner.type_lists[decl.bounds]) {
        const DefId parent = lowerer.bound_def(def.unit, bound);
        if (parent == target || interface_extends(package, lowerer, parent, target, depth + 1)) {
            return true;
        }
    }

    return false;
}

bool param_has_bound(
    const Package& package,
    const TypeLowerer& lowerer,
    const Typed& typed,
    const TypeNode& param,
    DefId interface,
    std::size_t depth
) {
    if (param.b == builtin_unit) {
        return true;
    }

    const front::Ast& owner = package.ast(param.b);
    const front::List<front::GenericParam> one{.start = param.a, .count = 1};
    const front::GenericParam& generic = owner.generic_params[one][0];
    const InterfaceClass wanted = typed.prelude.interface_of(interface);

    for (const front::TypeId bound : owner.type_lists[generic.bounds]) {
        const DefId def = lowerer.bound_def(param.b, bound);
        if (def == interface || interface_extends(package, lowerer, def, interface, depth)) {
            return true;
        }
        if (interface == typed.prelude.fn_once_interface && def == typed.prelude.fn_interface) {
            return true;
        }

        const InterfaceClass have = typed.prelude.interface_of(def);
        const bool implied = wanted == InterfaceClass::Eq && have == InterfaceClass::Ordered;
        if (implied || (wanted == InterfaceClass::Arithmetic && have == wanted)) {
            return true;
        }
    }

    return false;
}

bool adt_has_class(const Typed& typed, DefId adt, InterfaceClass wanted) {
    for (const DefId def : typed.prelude.defs_of(wanted)) {
        if (typed.sigs.conforms(adt, def)) {
            return true;
        }
    }

    return wanted == InterfaceClass::Eq && adt_has_class(typed, adt, InterfaceClass::Ordered);
}

bool type_satisfies_bound(
    const Package& package,
    const base::Interner& interner,
    const TypeLowerer& lowerer,
    const Typed& typed,
    const TypeTable& table,
    TypeRef type,
    DefId interface,
    std::size_t depth
) {
    if (depth >= max_bound_depth) {
        return true;
    }

    const TypeNode node = table.node(type);
    const InterfaceClass wanted = typed.prelude.interface_of(interface);

    if (wanted == InterfaceClass::Linear) {
        return true;
    }
    if (wanted == InterfaceClass::Detached) {
        if (node.kind == TypeKind::Error || node.kind == TypeKind::Infer ||
            node.kind == TypeKind::SelfParam) {
            return true;
        }
        return is_detached_type(package, interner, lowerer, typed, table, type);
    }

    const bool fn_bound = interface == typed.prelude.fn_interface;
    const bool fn_once_bound = interface == typed.prelude.fn_once_interface;
    if ((fn_bound || fn_once_bound) && node.kind != TypeKind::Param) {
        const bool closure = node.kind == TypeKind::Closure &&
            (fn_once_bound || !typed.closures.info(node.a).is_once);
        const bool callable = closure || node.kind == TypeKind::Fn ||
            (fn_once_bound && node.kind == TypeKind::FnOnce);
        const bool unknown = node.kind == TypeKind::Error || node.kind == TypeKind::Infer ||
            node.kind == TypeKind::SelfParam;
        return callable || unknown;
    }

    switch (node.kind) {
    case TypeKind::Error:
    case TypeKind::Infer:
    case TypeKind::SelfParam:
        return true;
    case TypeKind::Param:
        return param_has_bound(package, lowerer, typed, node, interface, depth);
    case TypeKind::Adt: {
        if (wanted == InterfaceClass::Copy && is_linear_type(typed, table, type)) {
            return false;
        }
        if (typed.sigs.conforms(DefId{node.a}, interface)) {
            return true;
        }
        if (wanted == InterfaceClass::Eq || wanted == InterfaceClass::Arithmetic) {
            return adt_has_class(typed, DefId{node.a}, wanted);
        }
        const bool is_builtin = package.defs[DefId{node.a}].kind == DefKind::Builtin;
        return wanted == InterfaceClass::Opaque || wanted == InterfaceClass::Copy || is_builtin;
    }
    case TypeKind::Ref:
    case TypeKind::RefMut:
        if (wanted == InterfaceClass::Copy) {
            return node.kind == TypeKind::Ref;
        }
        if (wanted == InterfaceClass::Eq || wanted == InterfaceClass::Ordered) {
            return type_satisfies_bound(
                package,
                interner,
                lowerer,
                typed,
                table,
                TypeRef{node.a},
                interface,
                depth + 1
            );
        }
        return wanted == InterfaceClass::Opaque;
    case TypeKind::Closure:
        return wanted == InterfaceClass::Opaque;
    case TypeKind::Distinct:
        return type_satisfies_bound(
            package,
            interner,
            lowerer,
            typed,
            table,
            TypeRef{node.b},
            interface,
            depth + 1
        );
    case TypeKind::Raw:
    case TypeKind::Fn:
    case TypeKind::FnOnce:
    case TypeKind::Slice:
    case TypeKind::SliceMut:
    case TypeKind::Array:
        return wanted == InterfaceClass::Opaque || wanted == InterfaceClass::Copy ||
            (wanted == InterfaceClass::Eq && node.kind == TypeKind::Raw);
    default:
        break;
    }

    if (wanted == InterfaceClass::None) {
        return typed.sigs.conforms(typed.prelude.def_of(node.kind), interface);
    }
    return primitive_has_class(node.kind, wanted);
}

}
