#pragma once

#include <cstdint>
#include <vector>

#include "ir/env.hpp"
#include "types/layout.hpp"
#include "types/store.hpp"

namespace mosaic::interp {

class DropShapes {
  public:
    DropShapes(TypeStore& types, Layouts& layouts, const mir::Env& env);

    [[nodiscard]] bool needs_drop(RType type);
    [[nodiscard]] sema::DefId user_drop(RType type) const;
    [[nodiscard]] std::vector<SubstEntry> drop_substitution(RType type, sema::DefId method) const;

    [[nodiscard]] bool is_aggregate(RType type) const;

  private:
    enum class Verdict : std::uint8_t {
        Unknown,
        Computing,
        No,
        Yes,
    };

    [[nodiscard]] bool compute(RType type);

    TypeStore& types_;
    Layouts& layouts_;
    const mir::Env& env_;
    base::Symbol drop_name_;
    bool has_drop_name_ = false;
    std::vector<Verdict> verdicts_;
};

}
