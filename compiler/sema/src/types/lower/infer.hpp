#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "types/core/table.hpp"
#include "types/core/type.hpp"

namespace mosaic::sema {

enum class VarKind : std::uint8_t {
    General,
    Int,
    Float,
    Const,
};

inline constexpr std::size_t max_type_depth = 128;

class Inference {
  public:
    explicit Inference(TypeTable& types) : types_(types) {
    }

    [[nodiscard]] TypeRef fresh(VarKind kind);

    [[nodiscard]] TypeRef resolve(TypeRef type);

    [[nodiscard]] bool unify(TypeRef lhs, TypeRef rhs);

    [[nodiscard]] std::uint32_t find(std::uint32_t var);

    [[nodiscard]] VarKind kind_of(std::uint32_t var) {
        return kinds_[find(var)];
    }

    [[nodiscard]] TypeRef binding(std::uint32_t var) {
        return values_[find(var)];
    }

    [[nodiscard]] std::size_t count() const {
        return parents_.size();
    }

  private:
    [[nodiscard]] bool unify_at(TypeRef lhs, TypeRef rhs, std::size_t depth);
    [[nodiscard]] bool
    unify_all(std::span<const TypeRef> lhs, std::span<const TypeRef> rhs, std::size_t depth);
    [[nodiscard]] bool bind(std::uint32_t var, TypeRef type);
    [[nodiscard]] bool merge(std::uint32_t lhs, std::uint32_t rhs);
    [[nodiscard]] bool occurs(std::uint32_t var, TypeRef type, std::size_t depth);

    TypeTable& types_;
    std::vector<std::uint32_t> parents_;
    std::vector<VarKind> kinds_;
    std::vector<TypeRef> values_;
};

}
