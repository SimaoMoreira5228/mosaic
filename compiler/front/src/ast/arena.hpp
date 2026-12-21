#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ast/ids.hpp"

namespace mosaic::front {

template <typename Tag, typename T> class Arena {
  public:
    void reserve(std::size_t capacity) {
        items_.reserve(capacity);
    }

    Id<Tag> add(T value) {
        const Id<Tag> id{static_cast<std::uint32_t>(items_.size())};
        items_.push_back(std::move(value));
        return id;
    }

    [[nodiscard]] const T& operator[](Id<Tag> id) const {
        return items_[id.value];
    }

    [[nodiscard]] T& operator[](Id<Tag> id) {
        return items_[id.value];
    }

    [[nodiscard]] std::size_t size() const {
        return items_.size();
    }

    [[nodiscard]] const std::vector<T>& storage() const {
        return items_;
    }

  private:
    std::vector<T> items_;
};

template <typename T> class ListPool {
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

    [[nodiscard]] std::span<T> mutable_list(List<T> list) {
        return std::span<T>(items_).subspan(list.start, list.count);
    }

    [[nodiscard]] std::size_t size() const {
        return items_.size();
    }

    [[nodiscard]] const std::vector<T>& storage() const {
        return items_;
    }

  private:
    std::vector<T> items_;
};

class BytePool {
  public:
    void reserve(std::size_t capacity) {
        bytes_.reserve(capacity);
    }

    [[nodiscard]] std::string& buffer() {
        return bytes_;
    }

    [[nodiscard]] ByteRange since(std::size_t mark) const {
        return ByteRange{
            .start = static_cast<std::uint32_t>(mark),
            .count = static_cast<std::uint32_t>(bytes_.size() - mark),
        };
    }

    [[nodiscard]] std::string_view operator[](ByteRange range) const {
        return std::string_view(bytes_).substr(range.start, range.count);
    }

    [[nodiscard]] std::size_t size() const {
        return bytes_.size();
    }

    [[nodiscard]] std::string_view data() const {
        return bytes_;
    }

  private:
    std::string bytes_;
};

}
