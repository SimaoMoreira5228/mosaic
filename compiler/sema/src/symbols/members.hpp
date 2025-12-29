#pragma once

#include <cstdint>
#include <unordered_map>
#include <vector>

#include "ids.hpp"
#include "interner.hpp"

namespace mosaic::sema {

class MemberTable {
  public:
    DefId insert(DefId owner, base::Symbol name, DefId member) {
        const auto [slot, inserted] = map_.try_emplace(key(owner, name), member);
        return inserted ? DefId{} : slot->second;
    }

    [[nodiscard]] DefId find(DefId owner, base::Symbol name) const {
        const auto found = map_.find(key(owner, name));
        return found == map_.end() ? DefId{} : found->second;
    }

    void names_of(DefId owner, std::vector<base::Symbol>& out) const {
        for (const auto& [packed, member] : map_) {
            if (static_cast<std::uint32_t>(packed >> 32U) == owner.value) {
                out.push_back(base::Symbol{static_cast<std::uint32_t>(packed)});
            }
        }
    }

  private:
    static std::uint64_t key(DefId owner, base::Symbol name) {
        return (static_cast<std::uint64_t>(owner.value) << 32U) | name.value;
    }

    std::unordered_map<std::uint64_t, DefId> map_;
};

}
