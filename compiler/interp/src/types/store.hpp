#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "ast/ids.hpp"
#include "types/core/table.hpp"
#include "types/core/type.hpp"

namespace mosaic::interp {

using RType = front::Id<struct RTypeTag>;

struct RNode {
    sema::TypeKind kind = sema::TypeKind::Error;
    std::uint32_t a = 0;
    std::uint32_t first = 0;
    std::uint32_t count = 0;
};

struct SubstEntry {
    std::uint32_t unit = 0;
    std::uint32_t index = 0;
    RType type;

    auto operator<=>(const SubstEntry&) const = default;
};

inline constexpr std::size_t subst_words = 3;

class TypeStore {
  public:
    TypeStore();

    [[nodiscard]] RType
    make(sema::TypeKind kind, std::uint32_t a, std::span<const std::uint32_t> words);

    [[nodiscard]] RType primitive(sema::TypeKind kind) {
        return make(kind, 0, {});
    }

    [[nodiscard]] RType
    convert(const sema::TypeTable& table, sema::TypeRef type, std::span<const SubstEntry> subst);

    [[nodiscard]] const RNode& node(RType type) const {
        return nodes_[type.value];
    }

    [[nodiscard]] sema::TypeKind kind(RType type) const {
        return nodes_[type.value].kind;
    }

    [[nodiscard]] std::span<const std::uint32_t> words(RType type) const {
        const RNode& data = nodes_[type.value];
        return std::span<const std::uint32_t>(words_).subspan(data.first, data.count);
    }

    [[nodiscard]] RType inner(RType type) const {
        return RType{nodes_[type.value].a};
    }

    [[nodiscard]] std::uint64_t const_bits(RType type) const {
        const std::span<const std::uint32_t> parts = words(type);
        return static_cast<std::uint64_t>(parts[0]) | (static_cast<std::uint64_t>(parts[1]) << 32U);
    }

    [[nodiscard]] std::uint64_t array_length(RType type) const {
        return const_bits(type);
    }

    [[nodiscard]] std::vector<SubstEntry> closure_subst(RType type) const;

    void bind_params(
        const sema::TypeTable& table,
        sema::TypeRef pattern,
        RType actual,
        std::vector<SubstEntry>& bindings
    );

    [[nodiscard]] std::size_t size() const {
        return nodes_.size();
    }

  private:
    [[nodiscard]] RType
    run(const sema::TypeTable& table,
        sema::TypeRef type,
        std::span<const SubstEntry> subst,
        std::size_t depth);

    [[nodiscard]] std::uint64_t
    hash_of(sema::TypeKind kind, std::uint32_t a, std::span<const std::uint32_t> words) const;
    [[nodiscard]] RType find(
        std::uint64_t hash,
        sema::TypeKind kind,
        std::uint32_t a,
        std::span<const std::uint32_t> words
    ) const;
    void grow();

    std::vector<RNode> nodes_;
    std::vector<std::uint32_t> words_;
    std::vector<std::uint32_t> slots_;
};

}
