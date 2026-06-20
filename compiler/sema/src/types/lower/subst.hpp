#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "types/core/table.hpp"
#include "types/core/type.hpp"

namespace mosaic::sema {

class Substitution {
  public:
    explicit Substitution(TypeTable& types) : types_(types) {
    }

    void add(std::uint32_t unit, std::uint32_t start, std::span<const TypeRef> replacements);

    void bind_self(TypeRef replacement) {
        self_ = replacement;
    }

    [[nodiscard]] TypeRef apply(TypeRef type);

  private:
    struct Range {
        std::uint32_t unit = 0;
        std::uint32_t start = 0;
        std::uint32_t count = 0;
        std::uint32_t offset = 0;
    };

    [[nodiscard]] TypeRef run(TypeRef type, std::size_t depth);

    TypeTable& types_;
    std::vector<Range> ranges_;
    std::vector<TypeRef> replacements_;
    std::vector<TypeRef> scratch_;
    TypeRef self_;
};

}
