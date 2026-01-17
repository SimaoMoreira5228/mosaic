#pragma once

#include <compare>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace mosaic::base {

struct Symbol {
    std::uint32_t value = 0;

    auto operator<=>(const Symbol&) const = default;
};

class Interner {
  public:
    [[nodiscard]] Symbol intern(std::string_view text);

    [[nodiscard]] std::optional<Symbol> find(std::string_view text) const {
        const auto found = lookup_.find(text);
        if (found == lookup_.end()) {
            return std::nullopt;
        }
        return found->second;
    }

    [[nodiscard]] std::string_view resolve(Symbol symbol) const {
        return strings_[symbol.value];
    }

    [[nodiscard]] std::size_t size() const {
        return strings_.size();
    }

  private:
    std::deque<std::string> strings_;
    std::unordered_map<std::string_view, Symbol> lookup_;
};

}

template <> struct std::hash<mosaic::base::Symbol> {
    std::size_t operator()(mosaic::base::Symbol symbol) const noexcept {
        return std::hash<std::uint32_t>{}(symbol.value);
    }
};
