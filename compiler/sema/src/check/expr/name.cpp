#include <format>
#include <span>
#include <variant>

#include "check/body/checker.hpp"
#include "types/adt/variant.hpp"
#include "types/core/errors.hpp"

namespace mosaic::sema {

VariantRef BodyChecker::variant_of(DefId def) const {
    return sema::variant_of(package_, ctx_.typed.adts, def);
}

DefId BodyChecker::owner_adt(DefId owner) const {
    if (!owner.valid()) {
        return DefId{};
    }

    const Def& def = package_.defs[owner];
    const DefId candidate = def.kind == DefKind::Extend ? def.parent : owner;
    return ctx_.typed.adts.find(candidate) != nullptr ? candidate : DefId{};
}

const FnSig* BodyChecker::sig_of(const Resolution& resolution) const {
    const bool is_def = resolution.kind == ResKind::Item || resolution.kind == ResKind::Builtin;
    return is_def ? ctx_.typed.sigs.fn(DefId{resolution.id}) : nullptr;
}

void BodyChecker::require_unsafe(base::Span span, std::string_view what, bool allow_permissive) {
    if (in_unsafe() || (allow_permissive && permissive_)) {
        return;
    }

    error(
        type_error::unsafe,
        span,
        std::format("{} requires an `unsafe` block or `unsafe fn`", what)
    );
}

TypeRef BodyChecker::value_of(
    const Resolution& resolution,
    base::Span span,
    front::List<front::TypeId> generics
) {
    switch (resolution.kind) {
    case ResKind::Local:
        note_capture(resolution.id, false);
        return locals_[resolution.id].valid() ? locals_[resolution.id] : primitive(TypeKind::Error);
    case ResKind::Field:
        note_capture(0, false);
        return self_field(resolution, span);
    case ResKind::GenericParam: {
        const auto& params = ast().generic_params;
        if (resolution.id < params.size() && params.storage()[resolution.id].is_const) {
            const front::GenericParam& param = params.storage()[resolution.id];
            if (param.type.valid()) {
                const TypeRef type = ctx_.typed.units[unit_].ast_types[param.type.value];
                return type.valid() ? type : primitive(TypeKind::Error);
            }
        }
        return primitive(TypeKind::Error);
    }
    case ResKind::Item:
    case ResKind::Builtin:
        return value_of_def(DefId{resolution.id}, span, generics);
    default:
        return primitive(TypeKind::Error);
    }
}

TypeRef BodyChecker::value_of_def(DefId def, base::Span span, front::List<front::TypeId> generics) {
    const Def& data = package_.defs[def];

    switch (data.kind) {
    case DefKind::Fn:
    case DefKind::Method: {
        const FnSig* sig = ctx_.typed.sigs.fn(def);
        return sig != nullptr ? instantiate(*sig, generics, span, TypeRef{})
                              : primitive(TypeKind::Error);
    }
    case DefKind::Const: {
        if (def.value < ctx_.typed.deprecations.size() &&
            !ctx_.typed.deprecations[def.value].empty()) {
            warning(
                type_error::deprecated,
                span,
                std::format(
                    "`{}` is deprecated: {}",
                    text(data.name),
                    ctx_.typed.deprecations[def.value]
                )
            );
        }
        const TypeRef type = ctx_.typed.sigs.value(def);
        return type.valid() ? type : primitive(TypeKind::Error);
    }
    case DefKind::Variant:
    case DefKind::Builtin: {
        const VariantRef variant = variant_of(def);
        return variant.valid() ? variant_value(variant, span) : primitive(TypeKind::Error);
    }
    default:
        return primitive(TypeKind::Error);
    }
}

TypeRef BodyChecker::self_field(const Resolution& resolution, base::Span span) {
    const AdtInfo* info = ctx_.typed.adts.find(DefId{resolution.aux});
    if (info == nullptr) {
        return primitive(TypeKind::Error);
    }

    const auto fields = ctx_.typed.adts.fields(*info);
    const std::size_t index = resolution.id - info->field_base;
    if (index >= fields.size()) {
        return primitive(TypeKind::Error);
    }

    warn_deprecated_field(fields[index], span);

    const TypeRef declared = fields[index].type;
    const bool generic = info->param_count > 0 && self_.valid() && kind(self_) == TypeKind::Adt;
    if (!generic) {
        return declared;
    }

    Substitution subst(types_);
    const std::size_t mark = scratch_.size();
    for (const TypeRef arg : types_.args(self_)) {
        scratch_.push_back(arg);
    }

    subst.add(info->unit, info->param_base, std::span<const TypeRef>(scratch_).subspan(mark));
    scratch_.resize(mark);
    return subst.apply(declared);
}

TypeRef BodyChecker::variant_value(VariantRef variant, base::Span span) {
    const AdtInfo* info = ctx_.typed.adts.find(variant.adt);
    if (info == nullptr || variant.index >= info->count) {
        return primitive(TypeKind::Error);
    }

    const std::size_t mark = scratch_.size();
    for (std::uint32_t i = 0; i < info->param_count; ++i) {
        scratch_.push_back(fresh());
    }

    const auto args = std::span<const TypeRef>(scratch_).subspan(mark);
    const TypeRef adt = types_.adt(variant.adt, args);

    Substitution subst(types_);
    subst.add(info->unit, info->param_base, args);

    const VariantInfo& data = ctx_.typed.adts.variants_of(*info)[variant.index];
    warn_deprecated_variant(data, span);
    TypeRef result = adt;

    if (data.kind == front::VariantKind::Struct) {
        error(
            type_error::mismatch,
            span,
            std::format("struct variant `{}` must be built with braces", text(data.name))
        );
        result = primitive(TypeKind::Error);
    } else if (data.kind == front::VariantKind::Tuple) {
        const std::size_t base = scratch_.size();
        for (const Payload& payload : ctx_.typed.adts.payload(data)) {
            scratch_.push_back(subst.apply(payload.type));
        }

        result = types_.fn(std::span<const TypeRef>(scratch_).subspan(base), adt);
        scratch_.resize(base);
    }

    scratch_.resize(mark);
    return result;
}

void BodyChecker::warn_deprecated_field(const Payload& field, base::Span span) {
    if (field.deprecated.empty()) {
        return;
    }

    warning(
        type_error::deprecated,
        span,
        std::format("field `{}` is deprecated: {}", text(field.name), field.deprecated)
    );
}

void BodyChecker::warn_deprecated_variant(const VariantInfo& variant, base::Span span) {
    if (variant.deprecated.empty()) {
        return;
    }

    warning(
        type_error::deprecated,
        span,
        std::format("variant `{}` is deprecated: {}", text(variant.name), variant.deprecated)
    );
}

void BodyChecker::add_bounds(
    std::uint32_t unit,
    front::List<front::GenericParam> generics,
    std::size_t first_arg,
    base::Span span
) {
    if (unit == builtin_unit) {
        return;
    }

    const front::Ast& owner_ast = package_.ast(unit);
    const auto params = owner_ast.generic_params[generics];

    for (std::size_t i = 0; i < params.size(); ++i) {
        if (params[i].is_const) {
            continue;
        }
        bool skips_affine_check = false;

        for (const front::TypeId bound : owner_ast.type_lists[params[i].bounds]) {
            const DefId interface = ctx_.lowerer.bound_def(unit, bound);
            if (!interface.valid()) {
                continue;
            }

            const InterfaceClass bound_class = ctx_.typed.prelude.interface_of(interface);
            skips_affine_check = skips_affine_check || bound_class == InterfaceClass::Copy ||
                bound_class == InterfaceClass::Linear;

            TypeRef fn_sig;
            if (interface == ctx_.typed.prelude.fn_interface ||
                interface == ctx_.typed.prelude.fn_once_interface) {
                fn_sig = ctx_.typed.units[unit].ast_types[bound.value];
            }

            bounds_.push_back(
                BoundCheck{
                    .type = scratch_[first_arg + i],
                    .interface = interface,
                    .span = span,
                    .fn_sig = fn_sig,
                    .arena_allocator = {},
                }
            );
        }

        if (!skips_affine_check) {
            bounds_.push_back(
                BoundCheck{
                    .type = scratch_[first_arg + i],
                    .interface = {},
                    .span = span,
                    .fn_sig = {},
                    .affine = true,
                    .arena_allocator = {},
                }
            );
        }
    }

    add_arena_pairs(unit, generics, first_arg, span);
}

void BodyChecker::instantiate_extend(
    const FnSig& sig,
    Substitution& subst,
    base::Span span,
    TypeRef receiver
) {
    if (!sig.owner.valid() || package_.defs[sig.owner].kind != DefKind::Extend) {
        return;
    }

    const Def& def = package_.defs[sig.owner];
    const auto& decl = std::get<front::ExtendItem>(package_.ast(def.unit).items[def.item].data);
    if (decl.generics.empty()) {
        return;
    }

    const std::size_t mark = scratch_.size();
    for (std::uint32_t i = 0; i < decl.generics.count; ++i) {
        scratch_.push_back(fresh());
    }

    subst.add(def.unit, decl.generics.start, std::span<const TypeRef>(scratch_).subspan(mark));
    add_bounds(def.unit, decl.generics, mark, span);
    scratch_.resize(mark);

    if (receiver.valid() && sig.self_type.valid()) {
        static_cast<void>(infer_.unify(subst.apply(sig.self_type), receiver));
    }
}

std::vector<TypeRef> BodyChecker::bound_arguments(TypeRef receiver, DefId interface) {
    std::vector<TypeRef> arguments;
    if (!receiver.valid()) {
        return arguments;
    }

    TypeRef current = infer_.resolve(receiver);
    while (is_reference(types_.kind(current))) {
        current = infer_.resolve(TypeRef{types_.node(current).a});
    }

    const TypeNode param = types_.node(current);
    if (param.kind != TypeKind::Param || param.b == builtin_unit) {
        return arguments;
    }

    const front::Ast& owner = package_.ast(param.b);
    const front::List<front::GenericParam> one{.start = param.a, .count = 1};
    const front::GenericParam& generic = owner.generic_params[one][0];

    for (const front::TypeId bound : owner.type_lists[generic.bounds]) {
        if (ctx_.lowerer.bound_def(param.b, bound) != interface) {
            continue;
        }

        const auto* path = std::get_if<front::PathType>(&owner.types[bound].data);
        if (path == nullptr) {
            return arguments;
        }
        for (const front::TypeId argument : owner.type_lists[path->generics]) {
            arguments.push_back(ctx_.typed.units[param.b].ast_types[argument.value]);
        }
        return arguments;
    }
    return arguments;
}

TypeRef BodyChecker::instantiate(
    const FnSig& sig,
    front::List<front::TypeId> explicit_args,
    base::Span span,
    TypeRef receiver
) {
    const front::Ast& owner_ast = package_.ast(sig.unit);
    const std::size_t bound_mark = bounds_.size();
    const auto generics = owner_ast.generic_params[sig.generics];
    const auto given = ast().type_lists[explicit_args];

    const bool use_given = !given.empty() && given.size() == generics.size();
    if (!given.empty() && !use_given) {
        error(
            type_error::generic_arity,
            span,
            std::format("expected {} generic argument(s), found {}", generics.size(), given.size())
        );
    }

    Substitution subst(types_);
    const std::size_t mark = scratch_.size();

    for (std::size_t i = 0; i < generics.size(); ++i) {
        if (use_given) {
            const TypeRef given_type = out_.ast_types[given[i].value];
            if (generics[i].is_const && kind(given_type) != TypeKind::Error &&
                kind(given_type) != TypeKind::Const && kind(given_type) != TypeKind::ConstParam) {
                error(
                    type_error::generic_arity,
                    span,
                    std::format("const generic argument {} must be a constant integer", i + 1)
                );
                scratch_.push_back(primitive(TypeKind::Error));
            } else {
                scratch_.push_back(given_type);
            }
        } else if (generics[i].is_const) {
            scratch_.push_back(infer_.fresh(VarKind::Const));
        } else {
            scratch_.push_back(fresh());
        }
    }
    subst.add(sig.unit, sig.generics.start, std::span<const TypeRef>(scratch_).subspan(mark));

    add_bounds(sig.unit, sig.generics, mark, span);
    scratch_.resize(mark);

    instantiate_extend(sig, subst, span, receiver);

    const DefId adt = owner_adt(sig.owner);
    const AdtInfo* info = adt.valid() ? ctx_.typed.adts.find(adt) : nullptr;

    if (info != nullptr && info->param_count > 0) {
        const TypeRef resolved = receiver.valid() ? infer_.resolve(receiver) : TypeRef{};
        const bool matches = resolved.valid() && types_.kind(resolved) == TypeKind::Adt &&
            types_.adt_def(resolved) == adt;

        for (std::uint32_t i = 0; i < info->param_count; ++i) {
            scratch_.push_back(matches ? types_.args(resolved)[i] : fresh());
        }
        subst.add(info->unit, info->param_base, std::span<const TypeRef>(scratch_).subspan(mark));
        scratch_.resize(mark);
    }

    if (sig.owner.valid()) {
        const Def& def = package_.defs[sig.owner];

        if (def.kind == DefKind::Interface) {
            const auto& decl =
                std::get<front::InterfaceItem>(package_.ast(def.unit).items[def.item].data);

            const std::vector<TypeRef> bound = bound_arguments(receiver, sig.owner);
            for (std::uint32_t i = 0; i < decl.generics.count; ++i) {
                scratch_.push_back(i < bound.size() ? bound[i] : primitive(TypeKind::Error));
            }
            subst.add(
                def.unit,
                decl.generics.start,
                std::span<const TypeRef>(scratch_).subspan(mark)
            );
            scratch_.resize(mark);

            subst.bind_self(receiver.valid() ? receiver : fresh());
        } else if (ctx_.typed.prelude.interface_of(sig.owner) != InterfaceClass::None) {
            subst.bind_self(receiver.valid() ? receiver : fresh());
        }
    }

    for (std::size_t i = bound_mark; i < bounds_.size(); ++i) {
        if (bounds_[i].fn_sig.valid()) {
            bounds_[i].fn_sig = subst.apply(bounds_[i].fn_sig);
        }
    }

    return subst.apply(sig.type);
}

}
