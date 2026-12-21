#include "memory/memory.hpp"

#include <algorithm>

namespace mosaic::interp {

std::uint64_t Memory::allocate(std::uint64_t size, std::uint64_t align) {
    const std::uint64_t start = (top_ + align - 1) / align * align;
    if (start > limit_ || size > limit_ - start) {
        exhausted_ = true;
        return 0;
    }

    const std::uint64_t end = start + size;
    if (end > bytes_.size()) {
        bytes_.resize(std::max<std::uint64_t>(end, bytes_.size() * 2));
        if (paranoid_) {
            dead_.resize(bytes_.size(), 0);
        }
    }

    if (paranoid_) {
        clear_dead(start, size);
    }

    std::fill(
        bytes_.begin() + static_cast<std::ptrdiff_t>(start),
        bytes_.begin() + static_cast<std::ptrdiff_t>(end),
        std::byte{0}
    );
    top_ = end;
    return start;
}

std::uint64_t Memory::allocate_persistent(std::uint64_t size, std::uint64_t align) {
    const std::uint64_t address = allocate(size, align);
    if (address == 0) {
        return 0;
    }
    const std::uint64_t end = address + size;
    if (end > persistent_floor_) {
        persistent_floor_ = end;
    }
    return address;
}

std::uint64_t Memory::add_static(std::span<const std::byte> data) {
    const std::uint64_t address = allocate(data.size(), 1);
    if (address == 0 || data.empty()) {
        return address;
    }

    std::memcpy(bytes_.data() + address, data.data(), data.size());
    return address;
}

std::uint64_t Memory::load_sized(std::uint64_t address, std::uint32_t size) {
    switch (size) {
    case 1:
        return load<std::uint8_t>(address);
    case 2:
        return load<std::uint16_t>(address);
    case 4:
        return load<std::uint32_t>(address);
    case 8:
        return load<std::uint64_t>(address);
    default:
        return 0;
    }
}

void Memory::store_sized(std::uint64_t address, std::uint32_t size, std::uint64_t value) {
    switch (size) {
    case 1:
        store<std::uint8_t>(address, static_cast<std::uint8_t>(value));
        break;
    case 2:
        store<std::uint16_t>(address, static_cast<std::uint16_t>(value));
        break;
    case 4:
        store<std::uint32_t>(address, static_cast<std::uint32_t>(value));
        break;
    case 8:
        store<std::uint64_t>(address, value);
        break;
    default:
        break;
    }
}

void Memory::copy(std::uint64_t dest, std::uint64_t source, std::uint64_t size) {
    if (size == 0) {
        return;
    }

    const bool dest_internal = is_internal(dest, size);
    const bool source_internal = is_internal(source, size);
    const bool dest_external = !dest_internal && is_external(dest, size);
    const bool source_external = !source_internal && is_external(source, size);
    if ((!dest_internal && !dest_external) || (!source_internal && !source_external)) {
        faulted_ = true;
        return;
    }

    if (dest_internal && source_internal) {
        if (paranoid_) [[unlikely]] {
            std::memmove(dead_.data() + dest, dead_.data() + source, size);
        }
        std::memmove(bytes_.data() + dest, bytes_.data() + source, size);
        return;
    }

    void* dest_pointer =
        dest_internal ? static_cast<void*>(bytes_.data() + dest) : reinterpret_cast<void*>(dest);
    const void* source_pointer = source_internal ? static_cast<const void*>(bytes_.data() + source)
                                                 : reinterpret_cast<const void*>(source);
    if (dest_internal && paranoid_) [[unlikely]] {
        clear_dead(dest, size);
    }
    std::memmove(dest_pointer, source_pointer, size);
}

void Memory::zero(std::uint64_t address, std::uint64_t size) {
    if (size == 0) {
        return;
    }

    if (is_internal(address, size)) {
        if (paranoid_) [[unlikely]] {
            clear_dead(address, size);
        }
        std::memset(bytes_.data() + address, 0, size);
        return;
    }
    if (is_external(address, size)) {
        std::memset(reinterpret_cast<void*>(address), 0, size);
        return;
    }
    faulted_ = true;
}

void Memory::store_bytes(std::uint64_t address, std::span<const std::byte> data) {
    if (data.empty()) {
        return;
    }
    if (is_internal(address, data.size())) {
        if (paranoid_) [[unlikely]] {
            clear_dead(address, data.size());
        }
        std::memcpy(bytes_.data() + address, data.data(), data.size());
        return;
    }
    if (is_external(address, data.size())) {
        std::memcpy(reinterpret_cast<void*>(address), data.data(), data.size());
        return;
    }
    faulted_ = true;
}

std::span<const std::byte> Memory::view(std::uint64_t address, std::uint64_t size) {
    if (size == 0) {
        return {};
    }

    if (is_internal(address, size)) {
        if (paranoid_ && is_dead(address, size)) [[unlikely]] {
            dead_read_ = true;
            return {};
        }
        return std::span<const std::byte>(bytes_).subspan(address, size);
    }
    if (is_external(address, size)) {
        return std::span<const std::byte>(reinterpret_cast<const std::byte*>(address), size);
    }
    faulted_ = true;
    return {};
}

void Memory::poison(std::uint64_t address, std::uint64_t size) {
    if (size == 0 || !is_internal(address, size)) {
        return;
    }

    std::memset(dead_.data() + address, 1, size);
}

void Memory::unpoison(std::uint64_t address, std::uint64_t size) {
    if (size == 0 || !is_internal(address, size)) {
        return;
    }
    clear_dead(address, size);
}

void Memory::clear_dead(std::uint64_t address, std::uint64_t size) {
    std::memset(dead_.data() + address, 0, size);
}

bool Memory::is_dead(std::uint64_t address, std::uint64_t size) const {
    for (std::uint64_t i = 0; i < size; ++i) {
        if (dead_[address + i] != 0) {
            return true;
        }
    }
    return false;
}

}
