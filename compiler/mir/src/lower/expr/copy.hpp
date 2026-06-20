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
    [[nodiscard]] bool has_drop(sema::TypeRef type) const;

  private:
    [[nodiscard]] bool compute(sema::TypeRef type, std::size_t depth);
    [[nodiscard]] bool adt_is_copy(sema::TypeRef type, std::size_t depth);
    [[nodiscard]] bool payloads_are_copy(sema::TypeRef type, std::size_t depth);
    [[nodiscard]] bool param_is_copy(const sema::TypeNode& node) const;
    [[nodiscard]] bool closure_is_copy(std::uint32_t id, std::size_t depth);
    [[nodiscard]] bool derives_copy(sema::DefId def) const;

    const LowerContext& context_;
    sema::TypeTable& types_;
    std::unordered_map<std::uint32_t, bool> cache_;
};

}
