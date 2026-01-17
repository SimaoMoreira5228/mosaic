#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

#include "ir/body.hpp"
#include "ir/env.hpp"
#include "memory/memory.hpp"
#include "source_map.hpp"

namespace mosaic::interp {

inline constexpr std::uint32_t no_body = std::numeric_limits<std::uint32_t>::max();

class Program {
  public:
    Program(
        const mir::Mir& mir,
        const mir::Env& env,
        const base::SourceMap& sources,
        Memory& memory
    );

    [[nodiscard]] const mir::Mir& mir() const {
        return mir_;
    }

    [[nodiscard]] const mir::Env& env() const {
        return env_;
    }

    [[nodiscard]] const mir::Body& body(std::uint32_t index) const {
        return mir_.bodies[index];
    }

    [[nodiscard]] std::uint32_t body_count() const {
        return static_cast<std::uint32_t>(mir_.bodies.size());
    }

    [[nodiscard]] std::uint32_t body_of(sema::DefId def) const {
        return def.valid() && def.value < by_def_.size() ? by_def_[def.value] : no_body;
    }

    [[nodiscard]] std::uint32_t body_of_closure(std::uint32_t closure) const {
        return closure < by_closure_.size() ? by_closure_[closure] : no_body;
    }

    [[nodiscard]] std::uint64_t string_address(std::uint32_t body, mir::ConstId constant) const {
        return strings_[first_constant_[body] + constant.value];
    }

    [[nodiscard]] std::optional<std::uint32_t> find_main() const;

    [[nodiscard]] const base::SourceFile& file_of(std::uint32_t body) const {
        return sources_.file(env_.package.units[mir_.bodies[body].unit].file);
    }

  private:
    const mir::Mir& mir_;
    const mir::Env& env_;
    const base::SourceMap& sources_;
    std::vector<std::uint32_t> by_def_;
    std::vector<std::uint32_t> by_closure_;
    std::vector<std::uint32_t> first_constant_;
    std::vector<std::uint64_t> strings_;
};

}
