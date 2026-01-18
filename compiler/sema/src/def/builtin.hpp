#pragma once

#include <cstdint>
#include <unordered_map>

#include "def/def.hpp"
#include "interner.hpp"
#include "symbols/members.hpp"

namespace mosaic::sema {

enum class BuiltinKind : std::uint8_t {
    Primitive,
    Type,
    Interface,
    Variant,
    Function,
};

class BuiltinTable {
  public:
    void declare(DefTable& defs, base::Interner& interner, MemberTable& members);

    [[nodiscard]] DefId find(base::Symbol name) const {
        const auto found = map_.find(name);
        return found == map_.end() ? DefId{} : found->second;
    }

    [[nodiscard]] const std::unordered_map<base::Symbol, DefId>& all() const {
        return map_;
    }

  private:
    std::unordered_map<base::Symbol, DefId> map_;
};

[[nodiscard]] inline BuiltinKind builtin_kind(const Def& def) {
    return static_cast<BuiltinKind>(def.index);
}

}
