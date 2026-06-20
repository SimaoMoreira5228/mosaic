#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "ast/ast.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/resolve.hpp"
#include "types/core/typed.hpp"
#include "types/lower/const_eval.hpp"

namespace mosaic::sema {

class TypeLowerer {
  public:
    TypeLowerer(
        const Resolved& resolved,
        const base::Interner& interner,
        base::Diagnostics& diagnostics,
        Typed& typed
    );

    void lower_all();

    [[nodiscard]] TypeRef lower(std::uint32_t unit, front::TypeId id);

    [[nodiscard]] TypeRef self_type(DefId owner);

    [[nodiscard]] DefId bound_def(std::uint32_t unit, front::TypeId id) const;

  private:
    [[nodiscard]] TypeRef lower_node(std::uint32_t unit, front::TypeId id);
    [[nodiscard]] TypeRef lower_path(std::uint32_t unit, front::TypeId id);
    [[nodiscard]] TypeRef lower_array(std::uint32_t unit, const front::ArrayType& array);
    [[nodiscard]] TypeRef lower_fn(std::uint32_t unit, const front::FnPtrType& fn);
    [[nodiscard]] TypeRef lower_builtin(std::uint32_t unit, front::TypeId id, DefId def);
    [[nodiscard]] TypeRef lower_adt(std::uint32_t unit, front::TypeId id, DefId def);
    [[nodiscard]] TypeRef params_adt(DefId def);

    void error(std::uint32_t unit, base::Span span, std::string_view code, std::string message);

    const Resolved& resolved_;
    const base::Interner& interner_;
    base::Diagnostics& diagnostics_;
    Typed& typed_;
    ConstEval consts_;
    std::vector<TypeRef> scratch_;
    std::size_t depth_ = 0;
};

}
