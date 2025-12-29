#pragma once

#include <cstddef>
#include <span>
#include <utility>
#include <vector>

#include "ast/arena.hpp"
#include "ast/ids.hpp"

namespace mosaic::front {

template <typename T> class Scratch {
  public:
    explicit Scratch(std::vector<T>& buffer) : buffer_(buffer), mark_(buffer.size()) {
    }

    Scratch(const Scratch&) = delete;
    Scratch& operator=(const Scratch&) = delete;

    ~Scratch() {
        truncate();
    }

    void push(T value) {
        buffer_.push_back(std::move(value));
    }

    [[nodiscard]] std::size_t size() const {
        return buffer_.size() - mark_;
    }

    [[nodiscard]] List<T> finish(ListPool<T>& pool) {
        const List<T> list = pool.add(std::span<const T>(buffer_).subspan(mark_));
        truncate();
        return list;
    }

  private:
    void truncate() {
        buffer_.erase(buffer_.begin() + static_cast<std::ptrdiff_t>(mark_), buffer_.end());
    }

    std::vector<T>& buffer_;
    std::size_t mark_;
};

}
