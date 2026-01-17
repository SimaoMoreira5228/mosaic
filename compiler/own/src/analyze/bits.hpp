#pragma once

#include <bit>
#include <cstddef>
#include <cstdint>

namespace mosaic::own {

[[nodiscard]] inline bool bit_test(const std::uint64_t* words, std::uint32_t index) {
    return ((words[index >> 6U] >> (index & 63U)) & 1U) != 0;
}

inline void bit_set(std::uint64_t* words, std::uint32_t index) {
    words[index >> 6U] |= std::uint64_t{1} << (index & 63U);
}

inline void bit_clear(std::uint64_t* words, std::uint32_t index) {
    words[index >> 6U] &= ~(std::uint64_t{1} << (index & 63U));
}

inline void bit_zero(std::uint64_t* words, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        words[i] = 0;
    }
}

inline void bit_copy(std::uint64_t* to, const std::uint64_t* from, std::size_t count) {
    for (std::size_t i = 0; i < count; ++i) {
        to[i] = from[i];
    }
}

inline bool bit_merge(std::uint64_t* into, const std::uint64_t* from, std::size_t count) {
    bool changed = false;
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint64_t merged = into[i] | from[i];
        changed = changed || merged != into[i];
        into[i] = merged;
    }
    return changed;
}

template <typename Visit>
void bit_each(const std::uint64_t* words, std::size_t count, Visit&& visit) {
    for (std::size_t i = 0; i < count; ++i) {
        std::uint64_t word = words[i];
        while (word != 0) {
            const auto bit = static_cast<std::uint32_t>(std::countr_zero(word));
            visit(static_cast<std::uint32_t>(i * 64U) + bit);
            word &= word - 1;
        }
    }
}

}
