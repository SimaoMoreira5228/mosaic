#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "ast/ids.hpp"
#include "interner.hpp"
#include "package/resolve.hpp"

namespace mosaic::sema {

inline constexpr std::size_t max_const_depth = 32;

class ConstEval {
  public:
    ConstEval(const Resolved& resolved, const base::Interner& interner) :
        resolved_(resolved), interner_(interner) {
    }

    [[nodiscard]] std::optional<std::uint64_t> eval(std::uint32_t unit, front::ExprId expr) const;

  private:
    const Resolved& resolved_;
    const base::Interner& interner_;
};

}
