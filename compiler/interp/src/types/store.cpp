#include "types/store.hpp"

#include <algorithm>
#include <array>

namespace mosaic::interp {

namespace {

constexpr std::size_t max_depth = 64;
constexpr std::size_t initial_slots = 256;

std::uint64_t mix(std::uint64_t hash, std::uint64_t value) {
    constexpr std::uint64_t prime = 0x100000001b3ULL;
    return (hash ^ value) * prime;
}

}

TypeStore::TypeStore() : slots_(initial_slots, 0) {
}

std::uint64_t TypeStore::hash_of(
    sema::TypeKind kind,
    std::uint32_t a,
    std::span<const std::uint32_t> words
) const {
    std::uint64_t hash = 0xcbf29ce484222325ULL;
    hash = mix(hash, static_cast<std::uint64_t>(kind));
    hash = mix(hash, a);

    for (const std::uint32_t word : words) {
        hash = mix(hash, word);
    }
    return hash ^ (hash >> 29U);
}

RType TypeStore::find(
    std::uint64_t hash,
    sema::TypeKind kind,
    std::uint32_t a,
    std::span<const std::uint32_t> words
) const {
    const std::size_t mask = slots_.size() - 1;

    for (std::size_t i = hash & mask;; i = (i + 1) & mask) {
        const std::uint32_t slot = slots_[i];
        if (slot == 0) {
            return RType{};
        }

        const RNode& candidate = nodes_[slot - 1];
        if (candidate.kind != kind || candidate.a != a) {
            continue;
        }

        if (std::ranges::equal(this->words(RType{slot - 1}), words)) {
            return RType{slot - 1};
        }
    }
}

void TypeStore::grow() {
    slots_.assign(slots_.size() * 2, 0);
    const std::size_t mask = slots_.size() - 1;

    for (std::size_t index = 0; index < nodes_.size(); ++index) {
        const RNode& data = nodes_[index];
        const std::uint64_t hash =
            hash_of(data.kind, data.a, words(RType{static_cast<std::uint32_t>(index)}));

        std::size_t i = hash & mask;
        while (slots_[i] != 0) {
            i = (i + 1) & mask;
        }
        slots_[i] = static_cast<std::uint32_t>(index) + 1;
    }
}

RType TypeStore::make(sema::TypeKind kind, std::uint32_t a, std::span<const std::uint32_t> words) {
    const std::uint64_t hash = hash_of(kind, a, words);

    const RType existing = find(hash, kind, a, words);
    if (existing.valid()) {
        return existing;
    }

    if ((nodes_.size() + 1) * 2 > slots_.size()) {
        grow();
    }

    const auto id = static_cast<std::uint32_t>(nodes_.size());
    nodes_.push_back(
        RNode{
            .kind = kind,
            .a = a,
            .first = static_cast<std::uint32_t>(words_.size()),
            .count = static_cast<std::uint32_t>(words.size()),
        }
    );
    words_.insert(words_.end(), words.begin(), words.end());

    const std::size_t mask = slots_.size() - 1;
    std::size_t i = hash & mask;
    while (slots_[i] != 0) {
        i = (i + 1) & mask;
    }
    slots_[i] = id + 1;
    return RType{id};
}

std::vector<SubstEntry> TypeStore::closure_subst(RType type) const {
    std::vector<SubstEntry> entries;
    const std::span<const std::uint32_t> parts = words(type);

    for (std::size_t i = 0; i + subst_words <= parts.size(); i += subst_words) {
        entries.push_back(
            SubstEntry{.unit = parts[i], .index = parts[i + 1], .type = RType{parts[i + 2]}}
        );
    }
    return entries;
}

void TypeStore::bind_params(
    const sema::TypeTable& table,
    sema::TypeRef pattern,
    RType actual,
    std::vector<SubstEntry>& bindings
) {
    if (!pattern.valid() || !actual.valid()) {
        return;
    }

    const sema::TypeNode node = table.node(pattern);
    if (node.kind == sema::TypeKind::Param || node.kind == sema::TypeKind::ConstParam) {
        bindings.push_back(SubstEntry{.unit = node.b, .index = node.a, .type = actual});
        return;
    }

    const RNode& concrete = nodes_[actual.value];
    if (node.kind != concrete.kind) {
        return;
    }

    switch (node.kind) {
    case sema::TypeKind::Ref:
    case sema::TypeKind::RefMut:
    case sema::TypeKind::Raw:
    case sema::TypeKind::Slice:
    case sema::TypeKind::SliceMut:
        bind_params(table, sema::TypeRef{node.a}, RType{concrete.a}, bindings);
        return;
    case sema::TypeKind::Array: {
        bind_params(table, sema::TypeRef{node.a}, RType{concrete.a}, bindings);
        const RType length = make(sema::TypeKind::Const, 0, words(actual));
        bind_params(table, table.array_length_type(pattern), length, bindings);
        return;
    }
    case sema::TypeKind::Adt: {
        if (node.a != concrete.a) {
            return;
        }

        const std::span<const sema::TypeRef> pattern_args = table.args_of(node);
        const std::span<const std::uint32_t> actual_args = words(actual);
        for (std::size_t i = 0; i < pattern_args.size() && i < actual_args.size(); ++i) {
            bind_params(table, pattern_args[i], RType{actual_args[i]}, bindings);
        }
        return;
    }
    default:
        return;
    }
}

RType TypeStore::convert(
    const sema::TypeTable& table,
    sema::TypeRef type,
    std::span<const SubstEntry> subst
) {
    return run(table, type, subst, 0);
}

RType TypeStore::run(
    const sema::TypeTable& table,
    sema::TypeRef type,
    std::span<const SubstEntry> subst,
    std::size_t depth
) {
    if (!type.valid() || depth >= max_depth) {
        return RType{};
    }

    const sema::TypeNode node = table.node(type);

    switch (node.kind) {
    case sema::TypeKind::Ref:
    case sema::TypeKind::RefMut:
    case sema::TypeKind::Raw:
    case sema::TypeKind::Slice:
    case sema::TypeKind::SliceMut: {
        const RType inner = run(table, sema::TypeRef{node.a}, subst, depth + 1);
        if (!inner.valid()) {
            return RType{};
        }
        return make(node.kind, inner.value, {});
    }
    case sema::TypeKind::Array: {
        const RType element = run(table, sema::TypeRef{node.a}, subst, depth + 1);
        if (!element.valid()) {
            return RType{};
        }
        const RType length = run(table, table.array_length_type(type), subst, depth + 1);
        if (!length.valid() || kind(length) != sema::TypeKind::Const) {
            return RType{};
        }
        return make(node.kind, element.value, words(length));
    }
    case sema::TypeKind::Adt:
    case sema::TypeKind::Fn:
    case sema::TypeKind::FnOnce: {
        const bool signature = sema::is_fn_signature(node.kind);
        RType head;
        if (signature) {
            head = run(table, sema::TypeRef{node.a}, subst, depth + 1);
            if (!head.valid()) {
                return RType{};
            }
        }

        std::vector<std::uint32_t> parts;
        for (const sema::TypeRef arg : table.args_of(node)) {
            const RType converted = run(table, arg, subst, depth + 1);
            if (!converted.valid()) {
                return RType{};
            }
            parts.push_back(converted.value);
        }

        const std::uint32_t first = signature ? head.value : node.a;
        return make(node.kind, first, parts);
    }
    case sema::TypeKind::Closure: {
        std::vector<std::uint32_t> parts;
        for (const SubstEntry& entry : subst) {
            parts.push_back(entry.unit);
            parts.push_back(entry.index);
            parts.push_back(entry.type.value);
        }
        return make(node.kind, node.a, parts);
    }
    case sema::TypeKind::Distinct:
        return run(table, sema::TypeRef{node.b}, subst, depth + 1);
    case sema::TypeKind::Param:
    case sema::TypeKind::ConstParam: {
        for (const SubstEntry& entry : subst) {
            if (entry.unit == node.b && entry.index == node.a) {
                return entry.type;
            }
        }
        return RType{};
    }
    case sema::TypeKind::Const: {
        const std::array<std::uint32_t, 2> bits{node.a, node.b};
        return make(sema::TypeKind::Const, 0, bits);
    }
    case sema::TypeKind::Error:
    case sema::TypeKind::SelfParam:
    case sema::TypeKind::Infer:
        return RType{};
    default:
        return make(node.kind, 0, {});
    }
}

}
