#pragma once

#include <cstddef>
#include <vector>

#include "types/core/table.hpp"
#include "types/lower/infer.hpp"

namespace mosaic::sema {

class Finalizer {
  public:
    Finalizer(TypeTable& global, TypeTable& local, Inference& inference) :
        global_(global), local_(local), inference_(inference) {
    }

    [[nodiscard]] TypeRef finalize(TypeRef type);

  private:
    [[nodiscard]] TypeRef run(TypeRef type, std::size_t depth);

    TypeTable& global_;
    TypeTable& local_;
    Inference& inference_;
    std::vector<TypeRef> memo_;
    std::vector<TypeRef> scratch_;
};

}
