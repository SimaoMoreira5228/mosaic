#pragma once

#include <cstddef>
#include <string>

#include "interner.hpp"
#include "package/package.hpp"
#include "types/core/table.hpp"
#include "types/lower/infer.hpp"

namespace mosaic::sema {

class TypePrinter {
  public:
    TypePrinter(
        const TypeTable& types,
        const Package& package,
        const base::Interner& interner,
        Inference* inference
    ) : types_(types), package_(package), interner_(interner), inference_(inference) {
    }

    [[nodiscard]] std::string show(TypeRef type);

  private:
    void write(std::string& out, TypeRef type, std::size_t depth);
    void write_list(std::string& out, std::span<const TypeRef> list, std::size_t depth);
    void write_param(std::string& out, const TypeNode& node);

    const TypeTable& types_;
    const Package& package_;
    const base::Interner& interner_;
    Inference* inference_;
};

[[nodiscard]] std::string type_name(
    const TypeTable& types,
    const Package& package,
    const base::Interner& interner,
    TypeRef type
);
}
