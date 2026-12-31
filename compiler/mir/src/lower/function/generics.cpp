#include <utility>
#include <variant>
#include <vector>

#include "lower/lowerer.hpp"
#include "types/lower/subst.hpp"

namespace mosaic::mir {

namespace {

bool in_range(
    const sema::TypeNode& node,
    std::uint32_t unit,
    std::uint32_t start,
    std::uint32_t count
) {
    return node.b == unit && node.a >= start && node.a < start + count;
}

}

OwnerGenerics FunctionLowerer::owner_generics(const sema::FnSig& sig) const {
    if (!sig.owner.valid()) {
        return {};
    }

    const sema::Def& def = package_.defs[sig.owner];
    if (def.kind == sema::DefKind::Extend) {
        const front::Ast& ast = package_.ast(def.unit);
        const auto& extend = std::get<front::ExtendItem>(ast.items[def.item].data);
        if (!extend.generics.empty()) {
            return OwnerGenerics{
                .unit = def.unit,
                .start = extend.generics.start,
                .count = extend.generics.count,
            };
        }
    }

    const sema::DefId candidate = def.kind == sema::DefKind::Extend ? def.parent : sig.owner;
    const sema::AdtInfo* info = typed_.adts.find(candidate);
    if (info == nullptr) {
        return {};
    }
    return OwnerGenerics{.unit = info->unit, .start = info->param_base, .count = info->param_count};
}

void FunctionLowerer::match_types(
    const sema::FnSig& sig,
    const OwnerGenerics& owner,
    sema::TypeRef generic,
    sema::TypeRef actual
) {
    std::vector<std::pair<sema::TypeRef, sema::TypeRef>> work;
    work.emplace_back(generic, actual);

    while (!work.empty() && work.size() < 256) {
        const auto [left, right] = work.back();
        work.pop_back();

        if (!left.valid() || !right.valid()) {
            continue;
        }

        const sema::TypeNode g = body_.types.node(left);
        const sema::TypeNode a = body_.types.node(right);

        if (g.kind == sema::TypeKind::Param || g.kind == sema::TypeKind::ConstParam) {
            const bool mine = in_range(g, sig.unit, sig.generics.start, sig.generics.count) ||
                in_range(g, owner.unit, owner.start, owner.count);
            bool seen = false;
            for (const TypeArg& arg : found_) {
                seen = seen || arg.param == left;
            }
            if (mine && !seen) {
                found_.push_back(TypeArg{.param = left, .type = right});
            }
            continue;
        }

        const bool pointer = g.kind == sema::TypeKind::Ref || g.kind == sema::TypeKind::RefMut ||
            g.kind == sema::TypeKind::Raw || g.kind == sema::TypeKind::Slice ||
            g.kind == sema::TypeKind::SliceMut || g.kind == sema::TypeKind::Array;
        const bool pointer_like = a.kind == sema::TypeKind::Ref ||
            a.kind == sema::TypeKind::RefMut || a.kind == sema::TypeKind::Raw ||
            a.kind == sema::TypeKind::Slice || a.kind == sema::TypeKind::SliceMut ||
            a.kind == sema::TypeKind::Array;

        if (pointer && pointer_like) {
            work.emplace_back(sema::TypeRef{g.a}, sema::TypeRef{a.a});
            if (g.kind == sema::TypeKind::Array && a.kind == sema::TypeKind::Array) {
                work.emplace_back(
                    body_.types.array_length_type(left),
                    body_.types.array_length_type(right)
                );
            }
        } else if (g.kind == sema::TypeKind::Adt && a.kind == sema::TypeKind::Adt && g.a == a.a) {
            const auto left_args = body_.types.args_of(g);
            const auto right_args = body_.types.args_of(a);
            for (std::size_t i = 0; i < left_args.size() && i < right_args.size(); ++i) {
                work.emplace_back(left_args[i], right_args[i]);
            }
        } else if (sema::is_fn_signature(g.kind) && sema::is_fn_signature(a.kind)) {
            const auto left_args = body_.types.args_of(g);
            const auto right_args = body_.types.args_of(a);
            work.emplace_back(sema::TypeRef{g.a}, sema::TypeRef{a.a});
            for (std::size_t i = 0; i < left_args.size() && i < right_args.size(); ++i) {
                work.emplace_back(left_args[i], right_args[i]);
            }
        }
    }
}

void FunctionLowerer::infer_bounds(const sema::FnSig& sig, const OwnerGenerics& owner) {
    const auto actual_of = [&](std::uint32_t unit, std::uint32_t index, sema::TypeRef& out) {
        const sema::TypeRef param = body_.types.param(unit, index);
        for (const TypeArg& arg : found_) {
            if (arg.param == param) {
                out = arg.type;
                return true;
            }
        }
        return false;
    };

    bool changed = true;
    for (std::uint32_t pass = 0; changed && pass < 16; ++pass) {
        changed = false;
        const auto process = [&](std::uint32_t unit, std::uint32_t start, std::uint32_t count) {
            const front::Ast& source = package_.ast(unit);
            for (std::uint32_t i = 0; i < count; ++i) {
                sema::TypeRef actual;
                if (!actual_of(unit, start + i, actual)) {
                    continue;
                }
                const front::List<front::GenericParam> one{.start = start + i, .count = 1};
                const front::GenericParam& generic = source.generic_params[one][0];
                for (const front::TypeId bound : source.type_lists[generic.bounds]) {
                    const front::Type& bound_type = source.types[bound];
                    const auto* path = std::get_if<front::PathType>(&bound_type.data);
                    if (path == nullptr) {
                        continue;
                    }
                    const sema::Resolution& resolution = ctx_.resolved.units[unit].of(bound);
                    if (resolution.kind != sema::ResKind::Item &&
                        resolution.kind != sema::ResKind::Builtin) {
                        continue;
                    }
                    const sema::DefId interface{resolution.id};
                    if (interface.value >= package_.defs.size() ||
                        package_.defs[interface].kind != sema::DefKind::Interface) {
                        continue;
                    }

                    sema::TypeRef head = actual;
                    while (kind(head) == sema::TypeKind::Ref ||
                           kind(head) == sema::TypeKind::RefMut) {
                        head = body_.types.inner(head);
                    }
                    if (kind(head) != sema::TypeKind::Adt) {
                        continue;
                    }
                    const sema::DefId adt{body_.types.node(head).a};
                    if (!ctx_.typed.sigs.conforms(adt, interface)) {
                        continue;
                    }
                    const auto conformance = ctx_.typed.sigs.conformance_args(adt, interface);
                    const auto bound_args = source.type_lists[path->generics];
                    if (conformance.empty() || bound_args.empty()) {
                        continue;
                    }

                    sema::Substitution subst(body_.types);
                    const sema::AdtInfo* info = ctx_.typed.adts.find(adt);
                    if (info != nullptr && info->param_count > 0) {
                        const auto args = body_.types.args(head);
                        if (args.size() == info->param_count) {
                            subst.add(info->unit, info->param_base, args);
                        }
                    }
                    const std::size_t count_args = bound_args.size() < conformance.size()
                        ? bound_args.size()
                        : conformance.size();
                    for (std::size_t j = 0; j < count_args; ++j) {
                        const sema::TypeRef bound_arg =
                            ctx_.typed.units[unit].ast_types[bound_args[j].value];
                        const sema::TypeRef concrete = subst.apply(conformance[j]);
                        const std::size_t before = found_.size();
                        match_types(sig, owner, bound_arg, concrete);
                        if (found_.size() != before) {
                            changed = true;
                        }
                    }
                }
            }
        };
        process(sig.unit, sig.generics.start, sig.generics.count);
        if (owner.count > 0) {
            process(owner.unit, owner.start, owner.count);
        }
    }
}

List<TypeArg> FunctionLowerer::infer_type_args(
    const sema::FnSig& sig,
    std::span<const sema::TypeRef> params,
    sema::TypeRef ret,
    sema::TypeRef callee_type,
    sema::TypeRef receiver
) {
    static_cast<void>(callee_type);

    const OwnerGenerics owner = owner_generics(sig);
    const bool owner_generic = owner.count > 0;
    if (sig.generics.empty() && !owner_generic) {
        return {};
    }

    found_.clear();
    const auto declared = std::vector<sema::TypeRef>(
        typed_.types.args(sig.type).begin(),
        typed_.types.args(sig.type).end()
    );
    for (std::size_t i = 0; i < declared.size() && i < params.size(); ++i) {
        match_types(sig, owner, declared[i], params[i]);
    }
    match_types(sig, owner, typed_.types.ret(sig.type), ret);

    if (owner_generic && receiver.valid()) {
        sema::TypeRef adt = receiver;
        while (sema::is_reference(kind(adt))) {
            adt = body_.types.inner(adt);
        }

        match_types(sig, owner, sig.self_type, adt);

        if (kind(adt) == sema::TypeKind::Adt && body_.types.args(adt).size() == owner.count) {
            for (std::uint32_t i = 0; i < owner.count; ++i) {
                const front::GenericParam& generic =
                    package_.ast(owner.unit)
                        .generic_params[front::List<front::GenericParam>{
                            .start = owner.start + i,
                            .count = 1,
                        }][0];
                const sema::TypeRef param = generic.is_const
                    ? body_.types.const_param(owner.unit, owner.start + i)
                    : body_.types.param(owner.unit, owner.start + i);
                bool seen = false;
                for (const TypeArg& arg : found_) {
                    seen = seen || arg.param == param;
                }
                if (!seen) {
                    found_.push_back(TypeArg{.param = param, .type = body_.types.args(adt)[i]});
                }
            }
        }
    }

    infer_bounds(sig, owner);
    return body_.type_args.add(found_);
}

}
