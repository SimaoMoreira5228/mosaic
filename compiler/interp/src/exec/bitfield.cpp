#include <cstdint>
#include <span>

#include "exec/machine.hpp"

namespace mosaic::interp {

namespace {

constexpr std::size_t argument_slot = 2;

std::uint64_t
load_bits(Memory& memory, std::uint64_t base, std::uint64_t offset, std::uint32_t width) {
    std::uint64_t value = 0;
    for (std::uint32_t index = 0; index < width; ++index) {
        const std::uint64_t bit = offset + index;
        const std::uint8_t byte = memory.load<std::uint8_t>(base + bit / 8);
        value |= static_cast<std::uint64_t>((byte >> (bit % 8)) & 1) << index;
    }
    return value;
}

void store_bits(
    Memory& memory,
    std::uint64_t base,
    std::uint64_t offset,
    std::uint32_t width,
    std::uint64_t value
) {
    for (std::uint32_t index = 0; index < width; ++index) {
        const std::uint64_t bit = offset + index;
        const std::uint64_t address = base + bit / 8;
        const auto position = static_cast<unsigned>(bit % 8);
        const auto mask = static_cast<std::uint8_t>(1U << position);
        std::uint8_t byte = memory.load<std::uint8_t>(address);
        if (((value >> index) & 1) != 0) {
            byte |= mask;
        } else {
            byte &= static_cast<std::uint8_t>(~mask);
        }
        memory.store<std::uint8_t>(address, byte);
    }
}

std::uint64_t sign_extend(std::uint64_t value, std::uint32_t width) {
    if (width >= 64) {
        return value;
    }

    const std::uint64_t sign = 1ULL << (width - 1);
    if ((value & sign) == 0) {
        return value;
    }

    const std::uint64_t mask = (1ULL << width) - 1;
    return value | ~mask;
}

}

void Machine::exec_bitfield(const mir::Call& call, const CallTarget& target) {
    const sema::FnSig* sig = program_.env().typed.sigs.fn(target.def);
    if (sig == nullptr || !sig->bitfield.has_value()) {
        fault("E-INTERP-BITFIELD", "a bitfield accessor has no metadata");
        return;
    }

    const sema::BitfieldAccess& access = *sig->bitfield;
    const std::span<const mir::Operand> args = body_->operands_of(call.args);
    if (args.empty() || args.size() > 2) {
        fault("E-INTERP-BITFIELD", "a bitfield accessor takes a pointer and an optional value");
        return;
    }

    const Loc pointer = operand_loc(args[0], argument_slot);
    if (!pointer.ok) {
        return;
    }

    const std::uint64_t base = memory_.load<std::uint64_t>(pointer.address);
    if (base == 0) {
        fault("E-INTERP-BITFIELD", "bitfield access through a null pointer");
        return;
    }

    if (args.size() == 1) {
        std::uint64_t value = load_bits(memory_, base, access.offset, access.width);
        if (access.is_signed) {
            value = sign_extend(value, access.width);
        }

        const Loc dest = place_loc(call.dest);
        if (!dest.ok) {
            return;
        }
        memory_.store_sized(dest.address, layouts_.size_of(dest.type), value);
        mark_assigned(call.dest);
    } else {
        const Loc source = operand_loc(args[1], argument_slot);
        if (!source.ok) {
            return;
        }
        store_bits(memory_, base, access.offset, access.width, load_scalar(source));
        mark_assigned(call.dest);
    }

    if (call.target.valid()) {
        exec_goto(call.target);
    }
}

}
