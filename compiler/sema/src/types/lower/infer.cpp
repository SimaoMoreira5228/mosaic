#include "types/lower/infer.hpp"

#include <span>

namespace mosaic::sema {

TypeRef Inference::fresh(VarKind kind) {
    const auto var = static_cast<std::uint32_t>(parents_.size());

    parents_.push_back(var);
    kinds_.push_back(kind);
    values_.emplace_back();
    return types_.infer(var);
}

std::uint32_t Inference::find(std::uint32_t var) {
    std::uint32_t root = var;
    while (parents_[root] != root) {
        root = parents_[root];
    }

    while (parents_[var] != root) {
        const std::uint32_t next = parents_[var];
        parents_[var] = root;
        var = next;
    }

    return root;
}

TypeRef Inference::resolve(TypeRef type) {
    for (std::size_t steps = 0; steps < max_type_depth * 4; ++steps) {
        if (types_.kind(type) != TypeKind::Infer) {
            return type;
        }

        const std::uint32_t root = find(types_.node(type).a);
        if (!values_[root].valid()) {
            return types_.infer(root);
        }

        type = values_[root];
    }

    return TypeTable::primitive(TypeKind::Error);
}

bool Inference::unify(TypeRef lhs, TypeRef rhs) {
    return unify_at(lhs, rhs, 0);
}

bool Inference::unify_all(
    std::span<const TypeRef> lhs,
    std::span<const TypeRef> rhs,
    std::size_t depth
) {
    if (lhs.size() != rhs.size()) {
        return false;
    }

    bool ok = true;
    for (std::size_t i = 0; i < lhs.size(); ++i) {
        ok = unify_at(lhs[i], rhs[i], depth + 1) && ok;
    }
    return ok;
}

bool Inference::unify_at(TypeRef lhs, TypeRef rhs, std::size_t depth) {
    lhs = resolve(lhs);
    rhs = resolve(rhs);
    if (lhs == rhs) {
        return true;
    }

    const TypeNode left = types_.node(lhs);
    const TypeNode right = types_.node(rhs);
    if (left.kind == TypeKind::Error || right.kind == TypeKind::Error) {
        return true;
    }

    if (left.kind == TypeKind::Infer) {
        return bind(left.a, rhs);
    }
    if (right.kind == TypeKind::Infer) {
        return bind(right.a, lhs);
    }

    if (left.kind != right.kind) {
        return false;
    }
    if (depth >= max_type_depth) {
        return true;
    }

    switch (left.kind) {
    case TypeKind::Ref:
    case TypeKind::RefMut:
    case TypeKind::Raw:
    case TypeKind::Slice:
    case TypeKind::SliceMut:
        return unify_at(TypeRef{left.a}, TypeRef{right.a}, depth + 1);
    case TypeKind::Array:
        return unify_at(
                   TypeRef{left.a},
                   TypeRef{right.a},
                   depth + 1
               ) &&
            unify_at(
                types_.args_of(left)[0],
                types_.args_of(right)[0],
                depth + 1
            );
    case TypeKind::Adt:
        return left.a == right.a && unify_all(types_.args_of(left), types_.args_of(right), depth);
    case TypeKind::Fn:
    case TypeKind::FnOnce: {
        const bool params = unify_all(types_.args_of(left), types_.args_of(right), depth);
        return unify_at(TypeRef{left.a}, TypeRef{right.a}, depth + 1) && params;
    }
    default:
        return false;
    }
}

bool Inference::bind(std::uint32_t var, TypeRef type) {
    const std::uint32_t root = find(var);

    if (types_.kind(type) == TypeKind::Infer) {
        return merge(root, find(types_.node(type).a));
    }

    const TypeKind kind = types_.kind(type);
    if (kinds_[root] == VarKind::Int && !is_integer(kind)) {
        return false;
    }
    if (kinds_[root] == VarKind::Float && !is_float(kind)) {
        return false;
    }
    if (kinds_[root] == VarKind::Const && kind != TypeKind::Const) {
        return false;
    }
    if (occurs(root, type, 0)) {
        return false;
    }

    values_[root] = type;
    return true;
}

bool Inference::merge(std::uint32_t lhs, std::uint32_t rhs) {
    if (lhs == rhs) {
        return true;
    }

    const VarKind left = kinds_[lhs];
    const VarKind right = kinds_[rhs];
    if (left != VarKind::General && right != VarKind::General && left != right) {
        return false;
    }

    if (right == VarKind::General) {
        kinds_[rhs] = left;
    }
    parents_[lhs] = rhs;
    return true;
}

bool Inference::occurs(std::uint32_t var, TypeRef type, std::size_t depth) {
    if (depth >= max_type_depth) {
        return false;
    }

    type = resolve(type);
    const TypeNode node = types_.node(type);

    switch (node.kind) {
    case TypeKind::Infer:
        return find(node.a) == var;
    case TypeKind::Ref:
    case TypeKind::RefMut:
    case TypeKind::Raw:
    case TypeKind::Slice:
    case TypeKind::SliceMut:
    case TypeKind::Array:
        return occurs(var, TypeRef{node.a}, depth + 1);
    case TypeKind::Adt:
    case TypeKind::Fn:
    case TypeKind::FnOnce: {
        for (const TypeRef arg : types_.args_of(node)) {
            if (occurs(var, arg, depth + 1)) {
                return true;
            }
        }
        return is_fn_signature(node.kind) && occurs(var, TypeRef{node.a}, depth + 1);
    }
    default:
        return false;
    }
}

}
