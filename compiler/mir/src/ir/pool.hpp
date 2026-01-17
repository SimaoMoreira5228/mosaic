#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "ir/mir_ids.hpp"

namespace mosaic::mir {

template <typename T> class Pool {
  public:
    void reserve(std::size_t capacity) {
        items_.reserve(capacity);
    }

    List<T> add(std::span<const T> values) {
        const List<T> list{
            .start = static_cast<std::uint32_t>(items_.size()),
            .count = static_cast<std::uint32_t>(values.size()),
        };
        items_.insert(items_.end(), values.begin(), values.end());
        return list;
    }

    [[nodiscard]] std::span<const T> operator[](List<T> list) const {
        return std::span<const T>(items_).subspan(list.start, list.count);
    }

    [[nodiscard]] std::span<T> mutate(List<T> list) {
        return std::span<T>(items_).subspan(list.start, list.count);
    }

    [[nodiscard]] std::size_t size() const {
        return items_.size();
    }

  private:
    std::vector<T> items_;
};

}
