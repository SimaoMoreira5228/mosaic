#pragma once

#include <charconv>
#include <concepts>
#include <cstddef>
#include <string>
#include <string_view>

namespace mosaic::cgen {

class Buffer {
  public:
    Buffer& operator<<(std::string_view text) {
        text_.append(text);
        return *this;
    }

    Buffer& operator<<(char value) {
        text_.push_back(value);
        return *this;
    }

    template <std::integral T>
        requires(!std::same_as<T, char> && !std::same_as<T, bool>)
    Buffer& operator<<(T value) {
        char digits[24];
        const auto result = std::to_chars(digits, digits + sizeof digits, value);
        text_.append(digits, result.ptr);
        return *this;
    }

    void clear() {
        text_.clear();
    }

    void wrap(std::string_view prefix, std::string_view suffix) {
        text_.insert(0, prefix);
        text_.append(suffix);
    }

    void indent(std::size_t depth) {
        text_.append(depth * 4, ' ');
    }

    [[nodiscard]] const std::string& text() const {
        return text_;
    }

    [[nodiscard]] std::string_view view() const {
        return text_;
    }

    [[nodiscard]] bool empty() const {
        return text_.empty();
    }

    void quoted(std::string_view bytes);

    void identifier(std::string_view name);

    void float_literal(double value, bool single);

  private:
    std::string text_;
};

}
