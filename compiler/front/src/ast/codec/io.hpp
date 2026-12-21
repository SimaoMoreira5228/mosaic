#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ast/ids.hpp"
#include "interner.hpp"
#include "span.hpp"

namespace mosaic::front::codec {

class Writer {
  public:
    void u8(std::uint8_t value) {
        out_.push_back(static_cast<char>(value));
    }

    void boolean(bool value) {
        u8(value ? 1U : 0U);
    }

    void u32(std::uint32_t value) {
        for (int shift = 24; shift >= 0; shift -= 8) {
            u8(static_cast<std::uint8_t>((value >> static_cast<unsigned>(shift)) & 0xffU));
        }
    }

    void bytes(std::string_view value) {
        u32(static_cast<std::uint32_t>(value.size()));
        out_.append(value);
    }

    void symbol(const base::Interner& interner, base::Symbol value) {
        bytes(interner.resolve(value));
    }

    void span(base::Span value) {
        u32(value.start);
        u32(value.end);
    }

    template <typename Tag> void id(Id<Tag> value) {
        u32(value.value);
    }

    template <typename T> void list(List<T> value) {
        u32(value.start);
        u32(value.count);
    }

    template <typename Tag> void optional_id(Id<Tag> value) {
        boolean(value.valid());
        u32(value.valid() ? value.value : 0U);
    }

    void optional_symbol(const base::Interner& interner, std::optional<base::Symbol> value) {
        boolean(value.has_value());
        if (value) {
            symbol(interner, *value);
        }
    }

    template <typename T, typename Encode>
    void vector(const std::vector<T>& values, Encode&& encode) {
        u32(static_cast<std::uint32_t>(values.size()));
        for (const T& value : values) {
            encode(value);
        }
    }

    [[nodiscard]] std::string take() {
        return std::move(out_);
    }

  private:
    std::string out_;
};

class Reader {
  public:
    explicit Reader(std::string_view bytes) : bytes_(bytes) {
    }

    [[nodiscard]] bool u8(std::uint8_t& value) {
        if (cursor_ >= bytes_.size()) {
            return false;
        }
        value = static_cast<std::uint8_t>(bytes_[cursor_++]);
        return true;
    }

    [[nodiscard]] bool boolean(bool& value) {
        std::uint8_t raw = 0;
        if (!u8(raw) || raw > 1U) {
            return false;
        }
        value = raw != 0;
        return true;
    }

    [[nodiscard]] bool u32(std::uint32_t& value) {
        if (bytes_.size() - cursor_ < 4) {
            return false;
        }
        value = 0;
        for (int i = 0; i < 4; ++i) {
            value = (value << 8U) |
                static_cast<std::uint32_t>(static_cast<unsigned char>(bytes_[cursor_++]));
        }
        return true;
    }

    [[nodiscard]] bool bytes(std::string& value) {
        std::uint32_t length = 0;
        if (!u32(length) || length > bytes_.size() - cursor_) {
            return false;
        }
        value.assign(bytes_.substr(cursor_, length));
        cursor_ += length;
        return true;
    }

    [[nodiscard]] bool symbol(base::Interner& interner, base::Symbol& value) {
        std::string text;
        if (!bytes(text)) {
            return false;
        }
        value = interner.intern(text);
        return true;
    }

    [[nodiscard]] bool span(base::Span& value) {
        return u32(value.start) && u32(value.end);
    }

    template <typename Tag> [[nodiscard]] bool id(Id<Tag>& value) {
        return u32(value.value);
    }

    template <typename T> [[nodiscard]] bool list(List<T>& value) {
        return u32(value.start) && u32(value.count);
    }

    template <typename Tag> [[nodiscard]] bool optional_id(Id<Tag>& value) {
        bool valid = false;
        std::uint32_t raw = 0;
        if (!boolean(valid) || !u32(raw)) {
            return false;
        }
        value = valid ? Id<Tag>{raw} : Id<Tag>{};
        return true;
    }

    [[nodiscard]] bool
    optional_symbol(base::Interner& interner, std::optional<base::Symbol>& value) {
        bool present = false;
        if (!boolean(present)) {
            return false;
        }
        if (!present) {
            value.reset();
            return true;
        }
        base::Symbol read_symbol;
        if (!this->symbol(interner, read_symbol)) {
            return false;
        }
        value = read_symbol;
        return true;
    }

    [[nodiscard]] bool count(std::uint32_t& value) {
        if (!u32(value) || value > bytes_.size() - cursor_ + 1) {
            return false;
        }
        return true;
    }

    template <typename T, typename Decode>
    [[nodiscard]] bool vector(std::vector<T>& values, Decode&& decode) {
        std::uint32_t size = 0;
        if (!count(size)) {
            return false;
        }
        values.clear();
        values.reserve(size);
        for (std::uint32_t i = 0; i < size; ++i) {
            T value{};
            if (!decode(value)) {
                return false;
            }
            values.push_back(std::move(value));
        }
        return true;
    }

    [[nodiscard]] bool done() const {
        return cursor_ == bytes_.size();
    }

  private:
    std::string_view bytes_;
    std::size_t cursor_ = 0;
};

}
