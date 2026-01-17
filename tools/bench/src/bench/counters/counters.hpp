#pragma once

#include <cstdint>
#include <optional>

namespace mosaic::bench {

class InstructionCounter {
  public:
    InstructionCounter();
    ~InstructionCounter();

    InstructionCounter(const InstructionCounter&) = delete;
    InstructionCounter& operator=(const InstructionCounter&) = delete;
    InstructionCounter(InstructionCounter&&) = delete;
    InstructionCounter& operator=(InstructionCounter&&) = delete;

    [[nodiscard]] bool available() const {
        return descriptor_ >= 0;
    }

    void start() const;

    [[nodiscard]] std::optional<std::uint64_t> stop() const;

  private:
    int descriptor_ = -1;
};

}
