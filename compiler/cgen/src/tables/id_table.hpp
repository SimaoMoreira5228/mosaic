#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace mosaic::cgen {

class IdTable {
  public:
    static constexpr std::uint32_t none = std::numeric_limits<std::uint32_t>::max();

    IdTable() : slots_(initial_slots, 0) {
    }

    template <typename Equal>
    [[nodiscard]] std::uint32_t find(std::uint64_t hash, Equal&& equal) const {
        const std::size_t mask = slots_.size() - 1;

        for (std::size_t i = hash & mask;; i = (i + 1) & mask) {
            const std::uint32_t slot = slots_[i];
            if (slot == 0) {
                return none;
            }

            const std::uint32_t id = slot - 1;
            if (hashes_[id] == hash && equal(id)) {
                return id;
            }
        }
    }

    std::uint32_t add(std::uint64_t hash) {
        if ((hashes_.size() + 1) * 2 > slots_.size()) {
            grow();
        }

        const auto id = static_cast<std::uint32_t>(hashes_.size());
        hashes_.push_back(hash);
        place(id, hash);
        return id;
    }

    [[nodiscard]] std::size_t size() const {
        return hashes_.size();
    }

    static std::uint64_t mix(std::uint64_t hash, std::uint64_t value) {
        constexpr std::uint64_t prime = 0x100000001b3ULL;
        return (hash ^ value) * prime;
    }

    static constexpr std::uint64_t seed = 0xcbf29ce484222325ULL;

  private:
    static constexpr std::size_t initial_slots = 64;

    void place(std::uint32_t id, std::uint64_t hash) {
        const std::size_t mask = slots_.size() - 1;
        std::size_t i = hash & mask;

        while (slots_[i] != 0) {
            i = (i + 1) & mask;
        }
        slots_[i] = id + 1;
    }

    void grow() {
        slots_.assign(slots_.size() * 2, 0);

        for (std::size_t id = 0; id < hashes_.size(); ++id) {
            place(static_cast<std::uint32_t>(id), hashes_[id]);
        }
    }

    std::vector<std::uint32_t> slots_;
    std::vector<std::uint64_t> hashes_;
};

}
