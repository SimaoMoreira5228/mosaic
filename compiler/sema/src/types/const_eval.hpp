#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>

#include "ast/ids.hpp"
#include "package/resolve.hpp"

namespace mosaic::sema {

inline constexpr std::size_t max_const_depth = 32;

class ConstEval {
  public:
    explicit ConstEval(const Resolved& resolved) : resolved_(resolved) {
    }

    [[nodiscard]] std::optional<std::uint64_t> eval(std::uint32_t unit, front::ExprId expr) const;

  private:
    [[nodiscard]] std::optional<std::uint64_t>
    run(std::uint32_t unit, front::ExprId expr, std::size_t depth) const;

    const Resolved& resolved_;
};

}
