#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "program/program.hpp"
#include "types/layout.hpp"
#include "types/store.hpp"

namespace mosaic::interp {

struct LocalSlot {
    std::uint32_t offset = 0;
    RType type;
};

struct Plan {
    std::uint32_t body = 0;
    std::uint32_t size = 0;
    std::uint32_t locals = 0;
    std::uint32_t constants = 0;
    std::uint32_t subst = 0;
    std::uint32_t subst_count = 0;
};

class Plans {
  public:
    Plans(const Program& program, TypeStore& types, Layouts& layouts) :
        program_(program), types_(types), layouts_(layouts), by_body_(program.body_count()) {
    }

    [[nodiscard]] std::optional<std::uint32_t>
    find_or_create(std::uint32_t body, std::span<const SubstEntry> subst, std::string& error);

    [[nodiscard]] const Plan& plan(std::uint32_t id) const {
        return plans_[id];
    }

    [[nodiscard]] const LocalSlot& local(const Plan& plan, std::uint32_t index) const {
        return slots_[plan.locals + index];
    }

    [[nodiscard]] RType constant_type(const Plan& plan, std::uint32_t index) const {
        return constants_[plan.constants + index];
    }

    [[nodiscard]] std::span<const SubstEntry> subst_of(const Plan& plan) const {
        return std::span<const SubstEntry>(substs_).subspan(plan.subst, plan.subst_count);
    }

  private:
    const Program& program_;
    TypeStore& types_;
    Layouts& layouts_;
    std::vector<Plan> plans_;
    std::vector<LocalSlot> slots_;
    std::vector<RType> constants_;
    std::vector<SubstEntry> substs_;
    std::vector<std::vector<std::uint32_t>> by_body_;
};

}
