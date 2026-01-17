#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "bench/runner/staged.hpp"

namespace mosaic::bench {

class Phase {
  public:
    Phase() = default;
    virtual ~Phase() = default;

    Phase(const Phase&) = delete;
    Phase& operator=(const Phase&) = delete;
    Phase(Phase&&) = delete;
    Phase& operator=(Phase&&) = delete;

    [[nodiscard]] virtual std::string_view name() const = 0;

    virtual void run() = 0;

    virtual void release() = 0;

    [[nodiscard]] virtual std::uint64_t digest() const = 0;

    [[nodiscard]] virtual std::size_t errors() const = 0;
};

[[nodiscard]] std::vector<std::unique_ptr<Phase>> make_phases(Staged& staged);

[[nodiscard]] std::vector<std::string> format_outputs(const Staged& staged);

}
