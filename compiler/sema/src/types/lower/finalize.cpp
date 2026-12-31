#include "types/lower/finalize.hpp"

#include <algorithm>
#include <span>

namespace mosaic::sema {

TypeRef Finalizer::finalize(TypeRef type) {
    return run(type, 0);
}

TypeRef Finalizer::run(TypeRef type, std::size_t depth) {
    constexpr TypeRef error = TypeTable::primitive(TypeKind::Error);

    if (!type.valid()) {
        return error;
    }
    if (!local_.is_local(type)) {
        return type;
    }
    if (depth >= max_type_depth) {
        return error;
    }

    const std::size_t index = type.value - local_.base_size();
    if (memo_.size() <= index) {
        memo_.resize(local_.size() - local_.base_size() + 1, TypeRef{});
    }
    if (memo_[index].valid()) {
        return memo_[index];
    }

    const TypeRef resolved = inference_.resolve(type);
    if (resolved != type) {
        const TypeRef result = run(resolved, depth + 1);
        memo_.resize(std::max(memo_.size(), index + 1), TypeRef{});
        memo_[index] = result;
        return result;
    }

    const TypeNode node = local_.node(type);
    TypeRef result = type;

    switch (node.kind) {
    case TypeKind::Infer: {
        const VarKind kind = inference_.kind_of(node.a);
        if (kind == VarKind::Const) {
            result = error;
            break;
        }
        const TypeKind fallback = kind == VarKind::Int ? TypeKind::I32 : TypeKind::F64;
        result = kind == VarKind::General ? error : TypeTable::primitive(fallback);
        break;
    }
    case TypeKind::Ref:
    case TypeKind::RefMut:
        result = global_.ref(run(TypeRef{node.a}, depth + 1), node.kind == TypeKind::RefMut);
        break;
    case TypeKind::Raw:
        result = global_.raw(run(TypeRef{node.a}, depth + 1));
        break;
    case TypeKind::Slice:
    case TypeKind::SliceMut:
        result = global_.slice(run(TypeRef{node.a}, depth + 1), node.kind == TypeKind::SliceMut);
        break;
    case TypeKind::Array:
        result = global_.array_with_length(
            run(TypeRef{node.a}, depth + 1),
            run(local_.array_length_type(type), depth + 1)
        );
        break;
    case TypeKind::Adt:
    case TypeKind::Fn:
    case TypeKind::FnOnce: {
        const bool signature = is_fn_signature(node.kind);
        const TypeRef ret = signature ? run(TypeRef{node.a}, depth + 1) : TypeRef{};
        const std::size_t mark = scratch_.size();

        for (std::size_t i = 0; i < node.c; ++i) {
            const TypeRef arg = local_.args_of(node)[i];
            scratch_.push_back(run(arg, depth + 1));
        }

        const auto done = std::span<const TypeRef>(scratch_).subspan(mark);
        if (node.kind == TypeKind::Adt) {
            result = global_.adt(DefId{node.a}, done);
        } else if (node.kind == TypeKind::FnOnce) {
            result = global_.fn_once(done, ret);
        } else {
            result = global_.fn(done, ret);
        }
        scratch_.resize(mark);
        break;
    }
    case TypeKind::Closure:
        result = global_.closure(node.a);
        break;
    case TypeKind::Distinct:
        result = global_.distinct(DefId{node.a}, run(TypeRef{node.b}, depth + 1));
        break;
    case TypeKind::Param:
        result = global_.param(node.b, node.a);
        break;
    case TypeKind::Const:
        result = global_.constant(local_.const_bits(type));
        break;
    case TypeKind::ConstParam:
        result = global_.const_param(node.b, node.a);
        break;
    case TypeKind::SelfParam:
        result = global_.self_param(DefId{node.a});
        break;
    default:
        break;
    }

    memo_.resize(std::max(memo_.size(), index + 1), TypeRef{});
    memo_[index] = result;
    return result;
}

}
