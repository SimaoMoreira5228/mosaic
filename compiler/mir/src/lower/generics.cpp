#include <utility>
#include <vector>

#include "lower/lowerer.hpp"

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

const sema::AdtInfo* FunctionLowerer::owner_info(const sema::FnSig& sig) const {
    if (!sig.owner.valid()) {
        return nullptr;
    }

    const sema::Def& def = package_.defs[sig.owner];
    const sema::DefId candidate = def.kind == sema::DefKind::Extend ? def.parent : sig.owner;
    return typed_.adts.find(candidate);
}

void FunctionLowerer::match_types(
    const sema::FnSig& sig,
    const sema::AdtInfo* owner,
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

        if (g.kind == sema::TypeKind::Param) {
            const bool mine = in_range(g, sig.unit, sig.generics.start, sig.generics.count) ||
                (owner != nullptr &&
                 in_range(g, owner->unit, owner->param_base, owner->param_count));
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
        } else if (g.kind == sema::TypeKind::Adt && a.kind == sema::TypeKind::Adt && g.a == a.a) {
            const auto left_args = body_.types.args_of(g);
            const auto right_args = body_.types.args_of(a);
            for (std::size_t i = 0; i < left_args.size() && i < right_args.size(); ++i) {
                work.emplace_back(left_args[i], right_args[i]);
            }
        } else if (g.kind == sema::TypeKind::Fn && a.kind == sema::TypeKind::Fn) {
            const auto left_args = body_.types.args_of(g);
            const auto right_args = body_.types.args_of(a);
            work.emplace_back(sema::TypeRef{g.a}, sema::TypeRef{a.a});
            for (std::size_t i = 0; i < left_args.size() && i < right_args.size(); ++i) {
                work.emplace_back(left_args[i], right_args[i]);
            }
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

    const sema::AdtInfo* owner = owner_info(sig);
    const bool owner_generic = owner != nullptr && owner->param_count > 0;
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

        if (kind(adt) == sema::TypeKind::Adt &&
            body_.types.args(adt).size() == owner->param_count) {
            for (std::uint32_t i = 0; i < owner->param_count; ++i) {
                const sema::TypeRef param = body_.types.param(owner->unit, owner->param_base + i);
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

    return body_.type_args.add(found_);
}

}
