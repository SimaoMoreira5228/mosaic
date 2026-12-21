#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace mosaic::interp {

inline constexpr std::uint64_t scratch_base = 16;
inline constexpr std::uint64_t scratch_stride = 16;
inline constexpr std::uint64_t scratch_slots = 6;
inline constexpr std::uint64_t arena_start = 128;
inline constexpr std::uint64_t frame_align = 16;

class Memory {
  public:
    explicit Memory(std::uint64_t limit, bool paranoid = false, bool external = false) :
        limit_(limit), bytes_(arena_start), top_(arena_start), paranoid_(paranoid),
        external_(external) {
        if (paranoid_) {
            dead_.assign(arena_start, 0);
        }
    }

    [[nodiscard]] bool dead_read() const {
        return dead_read_;
    }

    void poison(std::uint64_t address, std::uint64_t size);

    void unpoison(std::uint64_t address, std::uint64_t size);

    [[nodiscard]] bool is_dead(std::uint64_t address, std::uint64_t size) const;

    [[nodiscard]] static constexpr std::uint64_t scratch(std::size_t slot) {
        return scratch_base + (slot * scratch_stride);
    }

    [[nodiscard]] std::uint64_t top() const {
        return top_;
    }

    [[nodiscard]] bool faulted() const {
        return faulted_;
    }

    [[nodiscard]] bool exhausted() const {
        return exhausted_;
    }

    [[nodiscard]] std::uint64_t allocate(std::uint64_t size, std::uint64_t align);

    [[nodiscard]] std::uint64_t allocate_persistent(std::uint64_t size, std::uint64_t align);

    void release(std::uint64_t mark) {
        const std::uint64_t target = mark < persistent_floor_ ? persistent_floor_ : mark;
        if (paranoid_ && target < top_) [[unlikely]] {
            poison(target, top_ - target);
        }
        top_ = target;
    }

    [[nodiscard]] std::uint64_t add_static(std::span<const std::byte> data);

    [[nodiscard]] bool is_internal(std::uint64_t address, std::uint64_t size) const {
        if (size == 0) {
            return true;
        }
        return address >= scratch_base && address <= bytes_.size() &&
            size <= bytes_.size() - address;
    }

    [[nodiscard]] bool is_external(std::uint64_t address, std::uint64_t size) const {
        if (size == 0) {
            return true;
        }
        if (!external_) {
            return false;
        }
        constexpr std::uint64_t max = ~std::uint64_t{0};
        return address >= limit_ && address <= max && size <= max - address;
    }

    [[nodiscard]] bool contains(std::uint64_t address, std::uint64_t size) const {
        return is_internal(address, size) || is_external(address, size);
    }

    template <typename T> [[nodiscard]] T load(std::uint64_t address) {
        T value{};
        if (is_internal(address, sizeof(T))) {
            if (paranoid_ && is_dead(address, sizeof(T))) [[unlikely]] {
                dead_read_ = true;
                return value;
            }
            std::memcpy(&value, bytes_.data() + address, sizeof(T));
            return value;
        }
        if (is_external(address, sizeof(T))) {
            std::memcpy(&value, reinterpret_cast<const void*>(address), sizeof(T));
            return value;
        }
        faulted_ = true;
        return value;
    }

    template <typename T> void store(std::uint64_t address, T value) {
        if (is_internal(address, sizeof(T))) {
            if (paranoid_) [[unlikely]] {
                clear_dead(address, sizeof(T));
            }
            std::memcpy(bytes_.data() + address, &value, sizeof(T));
            return;
        }
        if (is_external(address, sizeof(T))) {
            std::memcpy(reinterpret_cast<void*>(address), &value, sizeof(T));
            return;
        }
        faulted_ = true;
    }

    [[nodiscard]] std::uint64_t load_sized(std::uint64_t address, std::uint32_t size);

    void store_sized(std::uint64_t address, std::uint32_t size, std::uint64_t value);

    void copy(std::uint64_t dest, std::uint64_t source, std::uint64_t size);

    void zero(std::uint64_t address, std::uint64_t size);

    void store_bytes(std::uint64_t address, std::span<const std::byte> data);

    [[nodiscard]] std::span<const std::byte> view(std::uint64_t address, std::uint64_t size);

    [[nodiscard]] std::uint64_t to_host_pointer(std::uint64_t address) const {
        return static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(bytes_.data())) +
            address;
    }

    [[nodiscard]] std::uint64_t from_host_pointer(std::uint64_t address) const {
        const auto base =
            static_cast<std::uint64_t>(reinterpret_cast<std::uintptr_t>(bytes_.data()));
        if (address >= base && address < base + bytes_.size()) {
            return address - base;
        }
        return address;
    }

  private:
    void clear_dead(std::uint64_t address, std::uint64_t size);

    std::uint64_t limit_;
    std::vector<std::byte> bytes_;
    std::uint64_t top_;
    std::uint64_t persistent_floor_ = arena_start;
    bool faulted_ = false;
    bool exhausted_ = false;
    bool paranoid_ = false;
    bool external_ = false;
    bool dead_read_ = false;
    std::vector<std::uint8_t> dead_;
};

}
