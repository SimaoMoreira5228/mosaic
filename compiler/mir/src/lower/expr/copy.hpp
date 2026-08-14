#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>

#include "lower/context.hpp"
#include "types/core/table.hpp"
#include "types/core/type.hpp"

namespace mosaic::mir {

class CopyOracle {
  public:
    CopyOracle(const LowerContext& context, sema::TypeTable& types);

    [[nodiscard]] bool is_copy(sema::TypeRef type);
    [[nodiscard]] bool is_linear(sema::TypeRef type);
    [[nodiscard]] bool needs_drop(sema::TypeRef type);
    [[nodiscard]] bool needs_release(sema::TypeRef type);
    [[nodiscard]] bool has_user_drop(sema::TypeRef type) const;

  private:
    [[nodiscard]] bool compute(sema::TypeRef type, std::size_t depth);
    [[nodiscard]] bool adt_is_copy(sema::TypeRef type, std::size_t depth);
    [[nodiscard]] bool payloads_are_copy(sema::TypeRef type, std::size_t depth);
    [[nodiscard]] bool param_is_copy(const sema::TypeNode& node) const;
    [[nodiscard]] bool compute_needs_drop(sema::TypeRef type, std::size_t depth);
    [[nodiscard]] bool needs_drop_nested(sema::TypeRef type, std::size_t depth);
    [[nodiscard]] bool adt_needs_drop(sema::TypeRef type, std::size_t depth);
    [[nodiscard]] bool closure_needs_drop(std::uint32_t id, std::size_t depth);
    [[nodiscard]] bool closure_is_copy(std::uint32_t id, std::size_t depth);
    [[nodiscard]] bool derives_copy(sema::DefId def) const;

    const LowerContext& context_;
    sema::TypeTable& types_;
    std::unordered_map<std::uint32_t, bool> cache_;
    std::unordered_map<std::uint32_t, bool> drop_cache_;
    std::unordered_map<std::uint32_t, bool> linear_cache_;
};

}
