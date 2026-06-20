#include <algorithm>
#include <cstring>

#include "exec/arithmetic/numeric.hpp"
#include "exec/machine.hpp"

namespace mosaic::interp {

std::uint64_t Machine::load_scalar(const Loc& loc) {
    return memory_.load_sized(loc.address, layouts_.size_of(loc.type));
}

std::uint64_t Machine::load_signed(const Loc& loc) {
    const std::uint64_t raw = load_scalar(loc);
    const sema::TypeKind kind = types_.kind(loc.type);

    if (sema::is_signed(kind)) {
        return static_cast<std::uint64_t>(sign_extend(raw, sema::integer_bits(kind)));
    }
    return raw;
}

double Machine::load_float(const Loc& loc) {
    const sema::TypeKind kind = types_.kind(loc.type);
    if (kind == sema::TypeKind::F32 || kind == sema::TypeKind::CFloat) {
        return static_cast<double>(memory_.load<float>(loc.address));
    }
    return memory_.load<double>(loc.address);
}

void Machine::store_float(const Loc& loc, double value) {
    const sema::TypeKind kind = types_.kind(loc.type);
    if (kind == sema::TypeKind::F32 || kind == sema::TypeKind::CFloat) {
        memory_.store<float>(loc.address, static_cast<float>(value));
        return;
    }
    memory_.store<double>(loc.address, value);
}

void Machine::store_bool(const Loc& loc, bool value) {
    memory_.store<std::uint8_t>(loc.address, value ? 1 : 0);
}

void Machine::copy_value(Loc dest, const Loc& source) {
    memory_.copy(dest.address, source.address, layouts_.size_of(dest.type));
}

bool Machine::equal(RType type, std::uint64_t lhs, std::uint64_t rhs) {
    const sema::TypeKind kind = types_.kind(type);

    if (sema::is_float(kind)) {
        const Loc left{.address = lhs, .type = type, .ok = true};
        const Loc right{.address = rhs, .type = type, .ok = true};
        return load_float(left) == load_float(right);
    }

    if (kind == sema::TypeKind::Array) {
        const RType element = types_.inner(type);
        const std::uint32_t stride = layouts_.size_of(element);

        for (std::uint64_t i = 0; i < types_.array_length(type); ++i) {
            if (!equal(element, lhs + (i * stride), rhs + (i * stride))) {
                return false;
            }
        }
        return true;
    }

    if (is_sequence(kind)) {
        const auto left_length = memory_.load<std::uint64_t>(lhs + 8);
        if (left_length != memory_.load<std::uint64_t>(rhs + 8)) {
            return false;
        }

        const auto left = memory_.load<std::uint64_t>(lhs);
        const auto right = memory_.load<std::uint64_t>(rhs);
        const bool bytes = kind != sema::TypeKind::Slice && kind != sema::TypeKind::SliceMut;
        const RType element = bytes ? types_.primitive(sema::TypeKind::U8) : types_.inner(type);
        const std::uint32_t stride = layouts_.size_of(element);

        if (bytes) {
            const auto a = memory_.view(left, left_length);
            const auto b = memory_.view(right, left_length);
            return std::ranges::equal(a, b);
        }

        for (std::uint64_t i = 0; i < left_length; ++i) {
            if (!equal(element, left + (i * stride), right + (i * stride))) {
                return false;
            }
        }
        return true;
    }

    if (kind == sema::TypeKind::Adt || kind == sema::TypeKind::Closure) {
        const Layout layout = layouts_.of(type);
        std::uint32_t variant = 0;

        if (layout.is_enum) {
            const std::uint64_t left = memory_.load_sized(lhs, layout.tag_size);
            const std::uint64_t right = memory_.load_sized(rhs, layout.tag_size);
            if (left != right || left >= layout.variants) {
                return false;
            }
            variant = static_cast<std::uint32_t>(left);
        }

        for (std::uint32_t i = 0; i < layouts_.field_count(layout, variant); ++i) {
            const Field field = layouts_.field(layout, variant, i);
            if (!equal(field.type, lhs + field.offset, rhs + field.offset)) {
                return false;
            }
        }
        return true;
    }

    const std::uint32_t size = layouts_.size_of(type);
    return memory_.load_sized(lhs, size) == memory_.load_sized(rhs, size);
}

int Machine::order(RType type, std::uint64_t lhs, std::uint64_t rhs) {
    const sema::TypeKind kind = types_.kind(type);
    if (!is_sequence(kind) || kind == sema::TypeKind::Slice || kind == sema::TypeKind::SliceMut) {
        return 0;
    }

    const auto left_length = memory_.load<std::uint64_t>(lhs + 8);
    const auto right_length = memory_.load<std::uint64_t>(rhs + 8);
    const auto a = memory_.view(memory_.load<std::uint64_t>(lhs), left_length);
    const auto b = memory_.view(memory_.load<std::uint64_t>(rhs), right_length);

    const std::size_t common = std::min(a.size(), b.size());
    const int result = common == 0 ? 0 : std::memcmp(a.data(), b.data(), common);
    if (result != 0) {
        return result < 0 ? -1 : 1;
    }

    if (a.size() == b.size()) {
        return 0;
    }
    return a.size() < b.size() ? -1 : 1;
}

}
