#include "types/core/table.hpp"

#include <algorithm>
#include <vector>

namespace mosaic::sema {

namespace {

constexpr std::size_t initial_slots = 256;

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) {
    hash ^= value + 0x9e3779b97f4a7c15ULL + (hash << 6U) + (hash >> 2U);
    return hash;
}

std::uint64_t hash_of(
    TypeKind kind,
    std::uint32_t a,
    std::uint32_t b,
    std::uint32_t c,
    std::span<const TypeRef> args
) {
    std::uint64_t hash = mix(static_cast<std::uint64_t>(kind), a);

    if (!has_args(kind)) {
        return mix(mix(hash, b), c);
    }

    for (const TypeRef arg : args) {
        hash = mix(hash, arg.value);
    }
    return hash;
}

}

TypeTable::TypeTable() {
    nodes_.reserve(1024);
    args_.reserve(1024);

    for (std::uint32_t i = 0; i < primitive_count; ++i) {
        nodes_.push_back(TypeNode{.kind = static_cast<TypeKind>(i)});
    }

    slots_.assign(initial_slots, 0);
}

TypeTable::TypeTable(const TypeTable* base) :
    base_(base), base_size_(static_cast<std::uint32_t>(base->size())),
    base_args_size_(static_cast<std::uint32_t>(base->args_.size() + base->base_args_size_)) {
    slots_.assign(initial_slots, 0);
}

TypeTable TypeTable::overlay(const TypeTable& base) {
    return TypeTable(&base);
}

void TypeTable::reserve(std::size_t capacity) {
    nodes_.reserve(capacity);
}

TypeRef TypeTable::ref(TypeRef inner, bool is_mut) {
    const TypeKind kind = is_mut ? TypeKind::RefMut : TypeKind::Ref;
    return intern(kind, inner.value, 0, 0, {});
}

TypeRef TypeTable::raw(TypeRef inner) {
    return intern(TypeKind::Raw, inner.value, 0, 0, {});
}

TypeRef TypeTable::slice(TypeRef inner, bool is_mut) {
    const TypeKind kind = is_mut ? TypeKind::SliceMut : TypeKind::Slice;
    return intern(kind, inner.value, 0, 0, {});
}

TypeRef TypeTable::array_with_length(TypeRef element, TypeRef length) {
    return intern(TypeKind::Array, element.value, 0, 0, std::span(&length, 1));
}

TypeRef TypeTable::array(TypeRef element, std::uint64_t length) {
    return array_with_length(element, constant(length));
}

TypeRef TypeTable::constant(std::uint64_t bits) {
    return intern(
        TypeKind::Const,
        static_cast<std::uint32_t>(bits),
        static_cast<std::uint32_t>(bits >> 32U),
        0,
        {}
    );
}

TypeRef TypeTable::const_param(std::uint32_t unit, std::uint32_t index) {
    return intern(TypeKind::ConstParam, index, unit, 0, {});
}

TypeRef TypeTable::adt(DefId def, std::span<const TypeRef> args) {
    return intern(TypeKind::Adt, def.value, 0, 0, args);
}

TypeRef TypeTable::fn(std::span<const TypeRef> params, TypeRef ret) {
    return intern(TypeKind::Fn, ret.value, 0, 0, params);
}

TypeRef TypeTable::fn_once(std::span<const TypeRef> params, TypeRef ret) {
    return intern(TypeKind::FnOnce, ret.value, 0, 0, params);
}

TypeRef TypeTable::closure(std::uint32_t id) {
    return intern(TypeKind::Closure, id, 0, 0, {});
}

TypeRef TypeTable::distinct(DefId def, TypeRef underlying) {
    return intern(TypeKind::Distinct, def.value, underlying.value, 0, {});
}

TypeRef TypeTable::param(std::uint32_t unit, std::uint32_t index) {
    return intern(TypeKind::Param, index, unit, 0, {});
}

TypeRef TypeTable::self_param(DefId owner) {
    return intern(TypeKind::SelfParam, owner.value, 0, 0, {});
}

TypeRef TypeTable::infer(std::uint32_t var) {
    return intern(TypeKind::Infer, var, 0, 0, {});
}

TypeRef TypeTable::intern(
    TypeKind kind,
    std::uint32_t a,
    std::uint32_t b,
    std::uint32_t c,
    std::span<const TypeRef> args
) {
    const std::uint64_t hash = hash_of(kind, a, b, c, args);

    if (base_ != nullptr) {
        const TypeRef shared = base_->find(hash, kind, a, b, c, args);
        if (shared.valid()) {
            return shared;
        }
    }

    const TypeRef existing = find(hash, kind, a, b, c, args);
    if (existing.valid()) {
        return existing;
    }

    TypeNode node{.kind = kind, .a = a, .b = b, .c = c};
    if (has_args(kind)) {
        node.b = base_args_size_ + static_cast<std::uint32_t>(args_.size());
        node.c = static_cast<std::uint32_t>(args.size());
        args_.insert(args_.end(), args.begin(), args.end());
    }

    const TypeRef type{base_size_ + static_cast<std::uint32_t>(nodes_.size())};
    nodes_.push_back(node);
    insert(type, hash);
    return type;
}

TypeRef TypeTable::find(
    std::uint64_t hash,
    TypeKind kind,
    std::uint32_t a,
    std::uint32_t b,
    std::uint32_t c,
    std::span<const TypeRef> args
) const {
    const std::size_t mask = slots_.size() - 1;

    for (std::size_t i = hash & mask;; i = (i + 1) & mask) {
        const std::uint32_t slot = slots_[i];
        if (slot == 0) {
            return TypeRef{};
        }

        const TypeRef candidate{slot - 1};
        const TypeNode& data = node(candidate);
        if (data.kind != kind || data.a != a) {
            continue;
        }

        if (!has_args(kind)) {
            if (data.b == b && data.c == c) {
                return candidate;
            }
            continue;
        }

        if (std::ranges::equal(args_of(data), args)) {
            return candidate;
        }
    }
}

void TypeTable::insert(TypeRef type, std::uint64_t hash) {
    if ((occupied_ + 1) * 2 > slots_.size()) {
        grow();
    }

    const std::size_t mask = slots_.size() - 1;
    std::size_t i = hash & mask;
    while (slots_[i] != 0) {
        i = (i + 1) & mask;
    }

    slots_[i] = type.value + 1;
    ++occupied_;
}

void TypeTable::grow() {
    slots_.assign(slots_.size() * 2, 0);
    occupied_ = 0;

    const std::size_t mask = slots_.size() - 1;
    for (std::size_t index = 0; index < nodes_.size(); ++index) {
        const TypeNode& data = nodes_[index];
        const std::span<const TypeRef> args =
            has_args(data.kind) ? args_of(data) : std::span<const TypeRef>();
        const std::uint64_t hash = hash_of(data.kind, data.a, data.b, data.c, args);

        std::size_t i = hash & mask;
        while (slots_[i] != 0) {
            i = (i + 1) & mask;
        }

        slots_[i] = base_size_ + static_cast<std::uint32_t>(index) + 1;
        ++occupied_;
    }
}

TypeRef
import_type(TypeTable& global, const TypeTable& local, TypeRef type, std::vector<TypeRef>& memo) {
    if (!type.valid() || !local.is_local(type)) {
        return type;
    }

    const std::size_t base = local.base_size();
    const std::size_t index = type.value - base;
    if (memo.size() <= index) {
        memo.resize(local.size() - base, TypeRef{});
    }
    if (memo[index].valid()) {
        return memo[index];
    }

    const TypeNode node = local.node(type);
    TypeRef result;
    switch (node.kind) {
    case TypeKind::Ref:
        result = global.ref(import_type(global, local, TypeRef{node.a}, memo), false);
        break;
    case TypeKind::RefMut:
        result = global.ref(import_type(global, local, TypeRef{node.a}, memo), true);
        break;
    case TypeKind::Raw:
        result = global.raw(import_type(global, local, TypeRef{node.a}, memo));
        break;
    case TypeKind::Slice:
        result = global.slice(import_type(global, local, TypeRef{node.a}, memo), false);
        break;
    case TypeKind::SliceMut:
        result = global.slice(import_type(global, local, TypeRef{node.a}, memo), true);
        break;
    case TypeKind::Array:
        result = global.array_with_length(
            import_type(global, local, TypeRef{node.a}, memo),
            import_type(global, local, local.array_length_type(type), memo)
        );
        break;
    case TypeKind::Adt: {
        std::vector<TypeRef> args;
        for (const TypeRef arg : local.args_of(node)) {
            args.push_back(import_type(global, local, arg, memo));
        }
        result = global.adt(DefId{node.a}, args);
        break;
    }
    case TypeKind::Fn:
    case TypeKind::FnOnce: {
        std::vector<TypeRef> args;
        for (const TypeRef arg : local.args_of(node)) {
            args.push_back(import_type(global, local, arg, memo));
        }
        const TypeRef ret = import_type(global, local, TypeRef{node.a}, memo);
        result = node.kind == TypeKind::Fn ? global.fn(args, ret) : global.fn_once(args, ret);
        break;
    }
    case TypeKind::Closure:
        result = global.closure(node.a);
        break;
    case TypeKind::Distinct:
        result = global.distinct(DefId{node.a}, import_type(global, local, TypeRef{node.b}, memo));
        break;
    case TypeKind::Param:
        result = global.param(node.b, node.a);
        break;
    case TypeKind::Const:
        result = global.constant(local.const_bits(type));
        break;
    case TypeKind::ConstParam:
        result = global.const_param(node.b, node.a);
        break;
    case TypeKind::SelfParam:
        result = global.self_param(DefId{node.a});
        break;
    case TypeKind::Infer:
        result = global.infer(node.a);
        break;
    default:
        result = TypeTable::primitive(node.kind);
        break;
    }
    memo[index] = result;
    return result;
}

}
