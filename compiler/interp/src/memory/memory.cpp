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
    }

    std::fill(
        bytes_.begin() + static_cast<std::ptrdiff_t>(start),
        bytes_.begin() + static_cast<std::ptrdiff_t>(end),
        std::byte{0}
    );
    top_ = end;
    return start;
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

    if (!contains(dest, size) || !contains(source, size)) {
        faulted_ = true;
        return;
    }
    std::memmove(bytes_.data() + dest, bytes_.data() + source, size);
}

void Memory::zero(std::uint64_t address, std::uint64_t size) {
    if (size == 0) {
        return;
    }

    if (!contains(address, size)) {
        faulted_ = true;
        return;
    }
    std::memset(bytes_.data() + address, 0, size);
}

std::span<const std::byte> Memory::view(std::uint64_t address, std::uint64_t size) {
    if (size == 0) {
        return {};
    }

    if (!contains(address, size)) {
        faulted_ = true;
        return {};
    }
    return std::span<const std::byte>(bytes_).subspan(address, size);
}

}
