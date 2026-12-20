#include <algorithm>
#include <array>
#include <cstring>

#include "exec/machine.hpp"

namespace mosaic::interp {

namespace {

constexpr std::uint64_t argument_stride = 8;
constexpr std::size_t argument_slot = 2;

bool pointer_kind(sema::TypeKind kind) {
    return kind == sema::TypeKind::Raw || kind == sema::TypeKind::Ref ||
        kind == sema::TypeKind::RefMut;
}

}

const ForeignCall* Machine::find_foreign(sema::DefId def) const {
    if (options_.foreign_calls == nullptr || !def.valid()) {
        return nullptr;
    }
    for (std::size_t i = 0; i < options_.foreign_call_count; ++i) {
        if (options_.foreign_calls[i].def == def.value) {
            return &options_.foreign_calls[i];
        }
    }
    return nullptr;
}

void Machine::exec_foreign_call(const mir::Call& call, const ForeignCall& foreign) {
    const Loc dest = place_loc(call.dest);
    if (!dest.ok) {
        return;
    }

    const std::span<const mir::Operand> args = body_->operands_of(call.args);
    foreign_input_.assign(args.size() * argument_stride, 0);
    for (std::size_t i = 0; i < args.size(); ++i) {
        const Loc source = operand_loc(args[i], argument_slot);
        if (!source.ok) {
            return;
        }
        const std::uint32_t size = layouts_.size_of(source.type);
        if (size > argument_stride) {
            fault("E-INTERP-FOREIGN", "a C argument is larger than the interpreter call slot");
            return;
        }
        if (size == 0) {
            continue;
        }
        const std::span<const std::byte> bytes = memory_.view(source.address, size);
        if (bytes.size() != size) {
            return;
        }
        std::memcpy(foreign_input_.data() + (i * argument_stride), bytes.data(), size);

        if (pointer_kind(types_.kind(source.type))) {
            std::uint64_t pointer = 0;
            std::memcpy(&pointer, foreign_input_.data() + (i * argument_stride), size);
            if (pointer != 0 && memory_.is_internal(pointer, 1)) {
                pointer = memory_.to_host_pointer(pointer);
                std::memcpy(foreign_input_.data() + (i * argument_stride), &pointer, size);
            }
        }
    }

    std::array<std::uint8_t, argument_stride> output{};
    foreign.invoke(output.data(), foreign_input_.data());

    const std::uint32_t result_size = layouts_.size_of(dest.type);
    if (result_size > output.size()) {
        fault("E-INTERP-FOREIGN", "a C result is larger than the interpreter call slot");
        return;
    }
    if (result_size > 0) {
        if (pointer_kind(types_.kind(dest.type))) {
            std::uint64_t pointer = 0;
            std::memcpy(&pointer, output.data(), result_size);
            const std::uint64_t translated = memory_.from_host_pointer(pointer);
            if (translated != pointer) {
                std::memcpy(output.data(), &translated, result_size);
            }
        }
        memory_.store_bytes(
            dest.address,
            std::span<const std::byte>(
                reinterpret_cast<const std::byte*>(output.data()),
                result_size
            )
        );
    }

    mark_assigned(call.dest);
    if (running() && call.target.valid()) {
        exec_goto(call.target);
    }
}

}
