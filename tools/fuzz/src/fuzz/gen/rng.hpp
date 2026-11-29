#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace mosaic::fuzz {

class Rng {
  public:
    explicit Rng(std::uint64_t seed) : state_(seed) {
    }

    [[nodiscard]] std::uint64_t next() {
        state_ += 0x9E3779B97F4A7C15ULL;
        std::uint64_t mixed = state_;
        mixed = (mixed ^ (mixed >> 30U)) * 0xBF58476D1CE4E5B9ULL;
        mixed = (mixed ^ (mixed >> 27U)) * 0x94D049BB133111EBULL;
        return mixed ^ (mixed >> 31U);
    }

    [[nodiscard]] std::size_t below(std::size_t bound) {
        return static_cast<std::size_t>(next() % bound);
    }

    [[nodiscard]] int between(int low, int high) {
        const std::size_t span = static_cast<std::size_t>(high - low) + 1;
        return low + static_cast<int>(below(span));
    }

    [[nodiscard]] bool chance(int percent) {
        return between(0, 99) < percent;
    }

    [[nodiscard]] std::size_t weighted(const std::vector<int>& weights) {
        int total = 0;
        for (const int weight : weights) {
            total += weight;
        }

        int ticket = between(0, total - 1);
        for (std::size_t i = 0; i < weights.size(); ++i) {
            ticket -= weights[i];
            if (ticket < 0) {
                return i;
            }
        }
        return weights.size() - 1;
    }

  private:
    std::uint64_t state_;
};

}
