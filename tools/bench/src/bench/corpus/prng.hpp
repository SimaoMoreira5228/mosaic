#pragma once

#include <cstdint>

namespace mosaic::bench {

class Prng {
  public:
    explicit Prng(std::uint64_t seed) : state_(seed) {
    }

    std::uint64_t next() {
        state_ += 0x9E3779B97F4A7C15ULL;
        std::uint64_t z = state_;
        z = (z ^ (z >> 30U)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27U)) * 0x94D049BB133111EBULL;
        return z ^ (z >> 31U);
    }

    std::uint32_t below(std::uint32_t bound) {
        return static_cast<std::uint32_t>((next() >> 32U) % bound);
    }

    std::uint32_t between(std::uint32_t low, std::uint32_t high) {
        return low + below(high - low + 1);
    }

    bool chance(std::uint32_t percent) {
        return below(100) < percent;
    }

  private:
    std::uint64_t state_;
};

}
