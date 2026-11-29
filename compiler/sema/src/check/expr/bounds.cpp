#include <variant>

#include "check/body/checker.hpp"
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
    case InterfaceClass::None:
        return false;
    }
    return false;
}

}

bool BodyChecker::interface_extends(DefId interface, DefId target, std::size_t depth) const {
    if (depth >= max_bound_depth || !interface.valid()) {
        return false;
    }

    const Def& def = package_.defs[interface];
    if (def.kind != DefKind::Interface) {
        return false;
    }

    const front::Ast& owner = package_.ast(def.unit);
    const auto& decl = std::get<front::InterfaceItem>(owner.items[def.item].data);

    for (const front::TypeId bound : owner.type_lists[decl.bounds]) {
        const DefId parent = ctx_.lowerer.bound_def(def.unit, bound);
        if (parent == target || interface_extends(parent, target, depth + 1)) {
            return true;
        }
    }

    return false;
}

bool BodyChecker::param_has_bound(const TypeNode& param, DefId interface, std::size_t depth) {
    if (param.b == builtin_unit) {
        return true;
    }

    const front::Ast& owner = package_.ast(param.b);
    const front::List<front::GenericParam> one{.start = param.a, .count = 1};
    const front::GenericParam& generic = owner.generic_params[one][0];
    const InterfaceClass wanted = ctx_.typed.prelude.interface_of(interface);

    for (const front::TypeId bound : owner.type_lists[generic.bounds]) {
        const DefId def = ctx_.lowerer.bound_def(param.b, bound);
        if (def == interface || interface_extends(def, interface, depth)) {
            return true;
        }
        if (interface == ctx_.typed.prelude.fn_once_interface &&
            def == ctx_.typed.prelude.fn_interface) {
            return true;
        }

        const InterfaceClass have = ctx_.typed.prelude.interface_of(def);
        const bool implied = wanted == InterfaceClass::Eq && have == InterfaceClass::Ordered;
        if (implied || (wanted == InterfaceClass::Arithmetic && have == wanted)) {
            return true;
        }
    }

    return false;
}

bool BodyChecker::satisfies(
    const TypeTable& table,
    TypeRef type,
    DefId interface,
    std::size_t depth
) {
    if (depth >= max_bound_depth) {
        return true;
    }

    const TypeNode node = table.node(type);
    const InterfaceClass wanted = ctx_.typed.prelude.interface_of(interface);

    if (wanted == InterfaceClass::Linear) {
        return true;
    }

    const bool fn_bound = interface == ctx_.typed.prelude.fn_interface;
    const bool fn_once_bound = interface == ctx_.typed.prelude.fn_once_interface;
    if ((fn_bound || fn_once_bound) && node.kind != TypeKind::Param) {
        const bool closure = node.kind == TypeKind::Closure &&
            (fn_once_bound || !ctx_.typed.closures.info(node.a).is_once);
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
        return param_has_bound(node, interface, depth);
    case TypeKind::Adt: {
        if (wanted == InterfaceClass::Copy && is_linear_type(ctx_.typed, table, type)) {
            return false;
        }
        if (ctx_.typed.sigs.conforms(DefId{node.a}, interface)) {
            return true;
        }
        if (wanted == InterfaceClass::Eq || wanted == InterfaceClass::Arithmetic) {
            return adt_has_class(DefId{node.a}, wanted);
        }
        const bool is_builtin = package_.defs[DefId{node.a}].kind == DefKind::Builtin;
        return wanted == InterfaceClass::Opaque || wanted == InterfaceClass::Copy || is_builtin;
    }
    case TypeKind::Ref:
    case TypeKind::RefMut:
        if (wanted == InterfaceClass::Copy) {
            return node.kind == TypeKind::Ref;
        }
        if (wanted == InterfaceClass::Eq || wanted == InterfaceClass::Ordered) {
            return satisfies(table, TypeRef{node.a}, interface, depth + 1);
        }
        return wanted == InterfaceClass::Opaque;
    case TypeKind::Closure:
        return wanted == InterfaceClass::Opaque;
    case TypeKind::Distinct:
        return satisfies(table, TypeRef{node.b}, interface, depth + 1);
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
        return ctx_.typed.sigs.conforms(ctx_.typed.prelude.def_of(node.kind), interface);
    }
    return primitive_has_class(node.kind, wanted);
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
    const Signatures& sigs = ctx_.typed.sigs;

    for (const DefId def : ctx_.typed.prelude.defs_of(wanted)) {
        if (sigs.conforms(adt, def)) {
            return true;
        }
    }

    return wanted == InterfaceClass::Eq && adt_has_class(adt, InterfaceClass::Ordered);
}

}
