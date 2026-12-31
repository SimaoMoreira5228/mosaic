#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

#include "exec/machine.hpp"

namespace mosaic::interp {

namespace {

constexpr std::uint64_t argument_stride = 8;
constexpr std::size_t argument_slot = 2;

bool pointer_kind(sema::TypeKind kind) {
    return kind == sema::TypeKind::Raw || kind == sema::TypeKind::Ref ||
        kind == sema::TypeKind::RefMut;
}

std::uint64_t load_slot(const std::uint8_t* bytes, std::uint32_t size) {
    std::uint64_t value = 0;
    switch (size) {
    case 1: {
        std::uint8_t narrow = 0;
        std::memcpy(&narrow, bytes, 1);
        value = narrow;
        break;
    }
    case 2: {
        std::uint16_t narrow = 0;
        std::memcpy(&narrow, bytes, 2);
        value = narrow;
        break;
    }
    case 4: {
        std::uint32_t narrow = 0;
        std::memcpy(&narrow, bytes, 4);
        value = narrow;
        break;
    }
    case 8: {
        std::uint64_t wide = 0;
        std::memcpy(&wide, bytes, 8);
        value = wide;
        break;
    }
    default:
        if (size < argument_stride) {
            std::memcpy(&value, bytes, size);
        }
        break;
    }
    return value;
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
    std::vector<std::uint8_t> input(args.size() * argument_stride, 0);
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
        std::memcpy(input.data() + (i * argument_stride), bytes.data(), size);

        if (pointer_kind(types_.kind(source.type))) {
            std::uint64_t pointer = 0;
            std::memcpy(&pointer, input.data() + (i * argument_stride), size);
            if (pointer != 0 && memory_.is_internal(pointer, 1)) {
                pointer = memory_.to_host_pointer(pointer);
                std::memcpy(input.data() + (i * argument_stride), &pointer, size);
            }
        }
    }

    std::array<std::uint8_t, argument_stride> output{};
    foreign.invoke(output.data(), input.data());
    if (!running()) {
        return;
    }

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

void Machine::dispatch_foreign_callback(
    std::uint64_t callback,
    std::uint8_t* out,
    const std::uint8_t* in
) {
    if (!running()) {
        return;
    }
    if (callback == 0 || callback > fn_refs_.size()) {
        fault("E-INTERP-CALL", "a C callback value is not callable");
        return;
    }

    const FnRef function = fn_refs_[static_cast<std::size_t>(callback - 1)];
    const sema::FnSig* sig = program_.env().typed.sigs.fn(function.def);
    if (sig == nullptr) {
        fault("E-INTERP-CALL", "a C callback has no signature");
        return;
    }

    const sema::TypeTable& table = program_.env().typed.types;
    const std::span<const SubstEntry> subst =
        std::span<const SubstEntry>(fn_substs_).subspan(function.first, function.count);
    const std::span<const sema::TypeRef> params = table.args(sig->type);
    std::vector<std::uint64_t> args;
    args.reserve(params.size());
    for (std::size_t i = 0; i < params.size(); ++i) {
        const RType type = types_.convert(table, params[i], subst);
        if (!type.valid()) {
            fault("E-INTERP-TYPE", "a C callback parameter has no concrete runtime type");
            return;
        }
        const std::uint32_t size = layouts_.size_of(type);
        if (size > argument_stride) {
            fault("E-INTERP-FOREIGN", "a C callback argument is larger than the call slot");
            return;
        }
        std::uint64_t value = load_slot(in + (i * argument_stride), size);
        if (size != 0 && pointer_kind(types_.kind(type))) {
            value = memory_.from_host_pointer(value);
        }
        args.push_back(value);
    }

    const RType result_type = types_.convert(table, table.ret(sig->type), subst);
    if (!result_type.valid()) {
        fault("E-INTERP-TYPE", "a C callback result has no concrete runtime type");
        return;
    }
    const std::uint32_t result_size = layouts_.size_of(result_type);
    if (result_size > argument_stride) {
        fault("E-INTERP-FOREIGN", "a C callback result is larger than the call slot");
        return;
    }

    const std::uint64_t mark = stack_mark();
    std::uint64_t dest = 0;
    if (result_size > 0) {
        const Layout layout = layouts_.of(result_type);
        if (!layout.ok()) {
            fault("E-INTERP-TYPE", "a C callback result has no layout");
            return;
        }
        dest = allocate_stack(result_size, layout.align == 0 ? 1 : layout.align);
        if (dest == 0) {
            raise_named("stack_overflow", "the interpreter stack is exhausted");
            return;
        }
    }

    call_fn_ref(function, args, dest);
    if (!running()) {
        if (result_size > 0) {
            release_stack(mark);
        }
        return;
    }

    if (result_size > 0) {
        const std::span<const std::byte> bytes = memory_.view(dest, result_size);
        if (bytes.size() == result_size) {
            std::memcpy(out, bytes.data(), result_size);
            if (pointer_kind(types_.kind(result_type))) {
                std::uint64_t pointer = load_slot(out, result_size);
                if (pointer != 0 && memory_.is_internal(pointer, 1)) {
                    pointer = memory_.to_host_pointer(pointer);
                    std::memcpy(out, &pointer, result_size);
                }
            }
        }
        release_stack(mark);
    }
}

}
