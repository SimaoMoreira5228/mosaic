#include <format>
#include <vector>

#include "check/body/checker.hpp"
#include "types/core/errors.hpp"
#include "types/lower/subst.hpp"

namespace mosaic::sema {

namespace {

constexpr std::size_t max_copy_depth = 16;

}

bool BodyChecker::is_arena_type(TypeRef type) {
    if (report_table().kind(type) != TypeKind::Adt) {
        return false;
    }

    const AdtInfo* info = ctx_.typed.adts.find(report_table().adt_def(type));
    return info != nullptr && info->is_arena;
}

bool BodyChecker::param_is_copy(const TypeNode& param) {
    if (param.b == builtin_unit) {
        return true;
    }

    for (const DefId copy : ctx_.typed.prelude.defs_of(InterfaceClass::Copy)) {
        if (param_has_bound(param, copy, 0)) {
            return true;
        }
    }

    return false;
}

bool BodyChecker::is_copy_type(TypeRef type, std::size_t depth) {
    if (depth >= max_copy_depth) {
        return false;
    }

    TypeTable& table = report_table();
    const TypeNode node = table.node(type);

    switch (node.kind) {
    case TypeKind::Error:
    case TypeKind::Infer:
    case TypeKind::SelfParam:
    case TypeKind::Ref:
    case TypeKind::Raw:
    case TypeKind::Fn:
    case TypeKind::Slice:
        return true;
    case TypeKind::RefMut:
    case TypeKind::SliceMut:
    case TypeKind::String:
    case TypeKind::Closure:
    case TypeKind::FnOnce:
        return false;
    case TypeKind::Param:
        return param_is_copy(node);
    case TypeKind::Array:
        return is_copy_type(TypeRef{node.a}, depth + 1);
    case TypeKind::Distinct:
        return is_copy_type(TypeRef{node.b}, depth + 1);
    case TypeKind::Adt:
        break;
    default:
        return true;
    }

    const DefId def = table.adt_def(type);
    const std::span<const TypeRef> args = table.args(type);
    const bool builtin_wrapper = ctx_.typed.prelude.is_structural_wrapper(def);
    if (builtin_wrapper) {
        for (const TypeRef arg : args) {
            if (!is_copy_type(arg, depth + 1)) {
                return false;
            }
        }
        return true;
    }

    const AdtInfo* info = ctx_.typed.adts.find(def);
    if (info == nullptr || info->is_linear || !adt_has_class(def, InterfaceClass::Copy)) {
        return false;
    }

    const std::vector<TypeRef> actual(args.begin(), args.end());
    Substitution subst(table);
    subst.add(info->unit, info->param_base, actual);

    const auto payloads_are_copy = [&](std::span<const Payload> payloads) {
        for (const Payload& payload : payloads) {
            if (!is_copy_type(subst.apply(payload.type), depth + 1)) {
                return false;
            }
        }
        return true;
    };

    if (!info->is_enum) {
        return payloads_are_copy(ctx_.typed.adts.fields(*info));
    }

    for (const VariantInfo& variant : ctx_.typed.adts.variants_of(*info)) {
        if (!payloads_are_copy(ctx_.typed.adts.payload(variant))) {
            return false;
        }
    }
    return true;
}

bool BodyChecker::is_allocator_param(const front::GenericParam& param, std::uint32_t unit) {
    const front::Ast& ast = package_.ast(unit);

    for (const front::TypeId bound : ast.type_lists[param.bounds]) {
        const DefId interface = ctx_.lowerer.bound_def(unit, bound);
        if (interface.valid() && text(package_.defs[interface].name) == "Allocator") {
            return true;
        }
    }

    return false;
}

void BodyChecker::add_arena_pairs(
    std::uint32_t unit,
    front::List<front::GenericParam> generics,
    std::size_t first_arg,
    base::Span span
) {
    if (unit == builtin_unit) {
        return;
    }

    const auto params = package_.ast(unit).generic_params[generics];

    for (std::size_t allocator = 0; allocator < params.size(); ++allocator) {
        if (!is_allocator_param(params[allocator], unit)) {
            continue;
        }

        for (std::size_t stored = 0; stored < params.size(); ++stored) {
            if (stored == allocator) {
                continue;
            }

            bounds_.push_back(
                BoundCheck{
                    .type = scratch_[first_arg + stored],
                    .interface = {},
                    .span = span,
                    .fn_sig = {},
                    .arena_allocator = scratch_[first_arg + allocator],
                }
            );
        }
    }
}

void BodyChecker::report_repeats(Finalizer& finalizer) {
    for (const ArrayRepeatCheck& repeat : repeats_) {
        const TypeRef type = finalizer.finalize(repeat.type);
        if (is_copy_type(type, 0)) {
            continue;
        }

        error(
            type_error::copy,
            repeat.span,
            std::format("array repeat values must be `Copy`, but `{}` is not", show_report(type))
        );
    }
}

void BodyChecker::report_arena(const BoundCheck& bound, Finalizer& finalizer) {
    const TypeRef allocator = finalizer.finalize(bound.arena_allocator);
    if (!is_arena_type(allocator)) {
        return;
    }

    const TypeRef stored = finalizer.finalize(bound.type);
    if (is_arena_type(stored) || is_copy_type(stored, 0)) {
        return;
    }

    error(
        type_error::arena,
        bound.span,
        std::format(
            "values placed in the arena `{}` must be `Copy`, but `{}` is not, because an arena "
            "reset does not run drop glue",
            show_report(allocator),
            show_report(stored)
        )
    );
}

}
