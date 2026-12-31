#include <algorithm>
#include <type_traits>
#include <variant>

#include "exec/machine.hpp"

namespace mosaic::interp {

void Machine::eval_rvalue(const mir::Rvalue& value, Loc dest) {
    std::visit(
        [&](const auto& data) {
            using T = std::decay_t<decltype(data)>;

            if constexpr (std::is_same_v<T, mir::Use>) {
                eval_use(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Binary>) {
                eval_binary(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Unary>) {
                eval_unary(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Cast>) {
                eval_cast(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Aggregate>) {
                eval_aggregate(data, dest);
            } else if constexpr (std::is_same_v<T, mir::ArrayRepeat>) {
                const Loc source = operand_loc(data.value, 0);
                if (!source.ok) {
                    return;
                }
                const RType element = types_.inner(dest.type);
                const std::uint32_t stride = layouts_.size_of(element);
                const std::uint64_t count = types_.array_length(dest.type);
                const std::uint64_t mark = stack_mark();
                const std::uint64_t copied = allocate_stack(stride, frame_align);
                if (copied == 0 && stride != 0) {
                    raise_named("stack_overflow", "the interpreter stack is exhausted");
                    return;
                }
                memory_.copy(copied, source.address, stride);
                for (std::uint64_t i = 0; i < count; ++i) {
                    memory_.copy(dest.address + i * stride, copied, stride);
                }
                release_stack(mark);
            } else if constexpr (std::is_same_v<T, mir::Borrow>) {
                eval_borrow(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Discriminant>) {
                eval_discriminant(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Len>) {
                eval_len(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Subslice>) {
                eval_subslice(data, dest);
            } else if constexpr (std::is_same_v<T, mir::ViewParts>) {
                const Loc pointer = operand_loc(data.pointer, 0);
                const Loc length = operand_loc(data.length, 1);
                if (!pointer.ok || !length.ok) {
                    return;
                }
                memory_.store<std::uint64_t>(dest.address, load_scalar(pointer));
                memory_.store<std::uint64_t>(dest.address + 8, load_scalar(length));
            } else if constexpr (std::is_same_v<T, mir::CStringRaw>) {
                const Loc operand = operand_loc(data.operand, 0);
                if (!operand.ok) {
                    return;
                }

                const std::uint64_t pointer = memory_.load<std::uint64_t>(operand.address);
                if (data.op == mir::CStringRawOp::AsRaw) {
                    memory_.store_sized(dest.address, layouts_.size_of(dest.type), pointer);
                    return;
                }

                if (pointer == 0) {
                    fault("E-INTERP-CSTRING", "the C string pointer is null");
                    return;
                }

                std::uint64_t length = 0;
                while (memory_.contains(pointer + length, 1) &&
                       memory_.load<std::uint8_t>(pointer + length) != 0) {
                    length += 1;
                }
                if (!memory_.contains(pointer + length, 1)) {
                    fault(
                        "E-INTERP-CSTRING",
                        "the C string is not zero terminated inside interpreter memory"
                    );
                    return;
                }

                memory_.store<std::uint64_t>(dest.address, pointer);
                memory_.store<std::uint64_t>(dest.address + 8, length);
            } else if constexpr (
                std::is_same_v<T, mir::SizeOf> || std::is_same_v<T, mir::AlignOf>
            ) {
                const RType type = types_.convert(body_->types, data.type, plans_.subst_of(plan()));
                const Layout layout = layouts_.of(type);
                const std::uint64_t number =
                    std::is_same_v<T, mir::SizeOf> ? layout.size : layout.align;
                memory_.store_sized(dest.address, layouts_.size_of(dest.type), number);
            } else if constexpr (std::is_same_v<T, mir::Zero>) {
                memory_.zero(dest.address, layouts_.size_of(dest.type));
            } else if constexpr (std::is_same_v<T, mir::ConstGeneric>) {
                const RType type = types_.convert(body_->types, data.type, plans_.subst_of(plan()));
                if (types_.kind(type) != sema::TypeKind::Const) {
                    fault("E-INTERP-TYPE", "a const generic argument has no concrete value");
                    return;
                }
                memory_.store_sized(
                    dest.address,
                    layouts_.size_of(dest.type),
                    types_.const_bits(type)
                );
            } else if constexpr (std::is_same_v<T, mir::EarlyPending>) {
                const bool pending =
                    early_flag_ != 0 && memory_.load<std::uint8_t>(early_flag_) != 0;
                memory_.store<std::uint8_t>(dest.address, pending ? 1 : 0);
            } else if constexpr (std::is_same_v<T, mir::EarlySlot>) {
                memory_.store<std::uint64_t>(dest.address, early_slot_);
            } else if constexpr (std::is_same_v<T, mir::EarlySet>) {
                if (early_flag_ != 0) {
                    memory_.store<std::uint8_t>(early_flag_, 1);
                }
            } else if constexpr (std::is_same_v<T, mir::EarlyEnter>) {
                const Loc flag = operand_loc(data.flag, 0);
                const Loc slot = operand_loc(data.slot, 1);
                const Loc previous_flag = place_loc(data.previous_flag);
                const Loc previous_slot = place_loc(data.previous_slot);
                if (!flag.ok || !slot.ok || !previous_flag.ok || !previous_slot.ok) {
                    return;
                }

                memory_.store<std::uint64_t>(previous_flag.address, early_flag_);
                memory_.store<std::uint64_t>(previous_slot.address, early_slot_);
                early_flag_ = memory_.load<std::uint64_t>(flag.address);
                early_slot_ = memory_.load<std::uint64_t>(slot.address);
                if (early_flag_ != 0) {
                    memory_.store<std::uint8_t>(early_flag_, 0);
                }
            } else if constexpr (std::is_same_v<T, mir::EarlyLeave>) {
                const Loc previous_flag = place_loc(data.previous_flag);
                const Loc previous_slot = place_loc(data.previous_slot);
                if (!previous_flag.ok || !previous_slot.ok) {
                    return;
                }

                early_flag_ = memory_.load<std::uint64_t>(previous_flag.address);
                early_slot_ = memory_.load<std::uint64_t>(previous_slot.address);
            } else if constexpr (std::is_same_v<T, mir::SetTrapHandler>) {
                const Loc handler = operand_loc(data.handler, 0);
                if (!handler.ok) {
                    return;
                }

                const std::uint64_t id = memory_.load<std::uint64_t>(handler.address);
                if (id == 0 || id > fn_refs_.size()) {
                    fault("E-INTERP-CALL", "the trap handler is not callable");
                    return;
                }

                const FnRef reference = fn_refs_[id - 1];
                trap_handler_def_ = reference.def;
                trap_handler_subst_.assign(
                    fn_substs_.begin() + reference.first,
                    fn_substs_.begin() + reference.first + reference.count
                );
            } else if constexpr (std::is_same_v<T, mir::RawMemory>) {
                eval_raw_memory(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Thread>) {
                eval_thread(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Channel>) {
                eval_channel(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Atomic>) {
                const Loc pointer = operand_loc(data.pointer, 0);
                if (!pointer.ok) {
                    return;
                }

                const RType element =
                    types_.convert(body_->types, data.type, plans_.subst_of(plan()));
                const std::uint64_t address = memory_.load<std::uint64_t>(pointer.address);
                const std::uint32_t size = layouts_.size_of(element);

                const auto load_value = [&] {
                    return memory_.load_sized(address, size);
                };
                const auto store_value = [&](std::uint64_t next) {
                    memory_.store_sized(address, size, next);
                };

                if (data.op == mir::AtomicOp::Store) {
                    const Loc argument = operand_loc(data.value, 1);
                    if (argument.ok) {
                        memory_.copy(address, argument.address, size);
                    }
                    return;
                }

                const std::uint64_t old = load_value();
                memory_.store_sized(dest.address, layouts_.size_of(dest.type), old);

                if (data.op == mir::AtomicOp::Load) {
                    return;
                }

                const Loc argument = operand_loc(data.value, 1);
                if (!argument.ok) {
                    return;
                }

                if (data.op == mir::AtomicOp::Swap) {
                    memory_.copy(address, argument.address, size);
                    return;
                }

                if (data.op == mir::AtomicOp::CompareExchange) {
                    const Loc comparison = operand_loc(data.expected, 2);
                    if (comparison.ok && equal(element, address, comparison.address)) {
                        memory_.copy(address, argument.address, size);
                    }
                    return;
                }

                const std::uint64_t rhs = load_scalar(argument);
                std::uint64_t next = old;
                if (data.op == mir::AtomicOp::FetchAdd) {
                    next = old + rhs;
                } else if (data.op == mir::AtomicOp::FetchSub) {
                    next = old - rhs;
                } else if (data.op == mir::AtomicOp::FetchAnd) {
                    next = old & rhs;
                } else if (data.op == mir::AtomicOp::FetchOr) {
                    next = old | rhs;
                } else if (data.op == mir::AtomicOp::FetchXor) {
                    next = old ^ rhs;
                }
                store_value(next);
            } else {
                fault(
                    "E-INTERP-UNSUPPORTED",
                    "the program uses a construct that MIR cannot express yet"
                );
            }
        },
        value
    );
}

void Machine::eval_raw_memory(const mir::RawMemory& memory, Loc dest) {
    const Loc pointer = operand_loc(memory.pointer, 0);
    if (!pointer.ok) {
        return;
    }

    const RType element = types_.convert(body_->types, memory.type, plans_.subst_of(plan()));
    const std::uint32_t size = layouts_.size_of(element);
    const std::uint64_t address = memory_.load<std::uint64_t>(pointer.address);

    if (memory.op == mir::RawMemoryOp::Read) {
        memory_.copy(dest.address, address, size);
        return;
    }

    const Loc argument = operand_loc(memory.value, 1);
    if (!argument.ok) {
        return;
    }

    if (memory.op == mir::RawMemoryOp::Write) {
        memory_.copy(address, argument.address, size);
        return;
    }

    const Loc count = operand_loc(memory.count, 2);
    if (!count.ok) {
        return;
    }

    const std::uint64_t source = memory_.load<std::uint64_t>(argument.address);
    const std::uint64_t length = memory_.load<std::uint64_t>(count.address);
    memory_.copy(address, source, length * size);
}

void Machine::eval_use(const mir::Use& use, Loc dest) {
    const Loc source = operand_loc(use.operand, 0);
    if (!source.ok) {
        return;
    }
    copy_value(dest, source);
}

void Machine::eval_aggregate(const mir::Aggregate& aggregate, Loc dest) {
    const Layout layout = layouts_.of(dest.type);
    if (!layout.ok()) {
        fault("E-INTERP-TYPE", "an aggregate has no concrete runtime layout");
        return;
    }

    const std::uint64_t mark = stack_mark();
    const std::uint64_t scratch = allocate_stack(layout.size, frame_align);
    if (scratch == 0 && layout.size != 0) {
        raise_named("stack_overflow", "the interpreter stack is exhausted");
        return;
    }

    const std::span<const mir::Operand> operands = body_->operands_of(aggregate.operands);

    if (aggregate.kind == mir::AggregateKind::Array) {
        const RType element = types_.inner(dest.type);
        const std::uint32_t stride = layouts_.size_of(element);

        for (std::size_t i = 0; i < operands.size(); ++i) {
            const Loc source = operand_loc(operands[i], 0);
            if (!source.ok) {
                release_stack(mark);
                return;
            }
            memory_.copy(scratch + (i * stride), source.address, stride);
        }
    } else {
        const std::uint32_t variant =
            aggregate.kind == mir::AggregateKind::Variant ? aggregate.variant : 0;
        if (variant >= layout.variants) {
            fault("E-INTERP-TYPE", "an aggregate names a variant the type does not have");
            release_stack(mark);
            return;
        }

        if (layout.is_union) {
            if (operands.size() != 1 || aggregate.field >= layouts_.field_count(layout, variant)) {
                fault("E-INTERP-TYPE", "a union initializer must name exactly one field");
                release_stack(mark);
                return;
            }

            const Field field = layouts_.field(layout, variant, aggregate.field);
            const Loc source = operand_loc(operands[0], 0);
            if (!source.ok) {
                release_stack(mark);
                return;
            }
            memory_.copy(scratch + field.offset, source.address, layouts_.size_of(field.type));
        } else {
            if (layout.is_enum) {
                memory_.store_sized(scratch, layout.tag_size, variant);
            }

            const std::size_t count =
                std::min<std::size_t>(operands.size(), layouts_.field_count(layout, variant));
            for (std::size_t i = 0; i < count; ++i) {
                const Field field = layouts_.field(layout, variant, static_cast<std::uint32_t>(i));
                const Loc source = operand_loc(operands[i], 0);
                if (!source.ok) {
                    release_stack(mark);
                    return;
                }
                memory_.copy(scratch + field.offset, source.address, layouts_.size_of(field.type));
            }
        }
    }

    memory_.copy(dest.address, scratch, layout.size);
    release_stack(mark);
}

void Machine::eval_borrow(const mir::Borrow& borrow, Loc dest) {
    const Loc target = place_loc(borrow.place);
    if (!target.ok) {
        return;
    }
    memory_.store<std::uint64_t>(dest.address, target.address);
}

void Machine::eval_discriminant(const mir::Discriminant& discriminant, Loc dest) {
    const Loc target = place_loc(discriminant.place);
    if (!target.ok) {
        return;
    }

    const Layout layout = layouts_.of(target.type);
    std::uint64_t tag = 0;
    if (layout.is_enum) {
        tag = memory_.load_sized(target.address, layout.tag_size);
    }
    memory_.store_sized(dest.address, layouts_.size_of(dest.type), tag);
}

void Machine::eval_len(const mir::Len& len, Loc dest) {
    Loc target = place_loc(len.place);
    if (!target.ok) {
        return;
    }

    sema::TypeKind kind = types_.kind(target.type);
    while (kind == sema::TypeKind::Ref || kind == sema::TypeKind::RefMut) {
        target = Loc{
            .address = memory_.load<std::uint64_t>(target.address),
            .type = types_.inner(target.type),
            .ok = true,
        };
        kind = types_.kind(target.type);
    }

    std::uint64_t length = 0;
    if (kind == sema::TypeKind::Array) {
        length = types_.array_length(target.type);
    } else if (is_sequence(kind)) {
        length = memory_.load<std::uint64_t>(target.address + 8);
    } else {
        fault("E-INTERP-PROJECTION", "length of a value that is not an array, slice or string");
        return;
    }

    memory_.store_sized(dest.address, layouts_.size_of(dest.type), length);
}

void Machine::eval_subslice(const mir::Subslice& subslice, Loc dest) {
    const Loc target = place_loc(subslice.place);
    if (!target.ok) {
        return;
    }

    const Loc lower = operand_loc(subslice.lower, 0);
    if (!lower.ok) {
        return;
    }
    const std::uint64_t low = load_scalar(lower);

    const Loc upper = operand_loc(subslice.upper, 1);
    if (!upper.ok) {
        return;
    }
    const std::uint64_t high = load_scalar(upper);

    const sema::TypeKind kind = types_.kind(target.type);
    std::uint64_t start = target.address;
    std::uint64_t length = 0;
    RType element;

    if (kind == sema::TypeKind::Array) {
        length = types_.array_length(target.type);
        element = types_.inner(target.type);
    } else if (is_sequence(kind)) {
        start = memory_.load<std::uint64_t>(target.address);
        length = memory_.load<std::uint64_t>(target.address + 8);
        const bool slice = kind == sema::TypeKind::Slice || kind == sema::TypeKind::SliceMut;
        element = slice ? types_.inner(target.type) : types_.primitive(sema::TypeKind::U8);
    } else {
        fault("E-INTERP-PROJECTION", "slicing a value that is not an array, slice or string");
        return;
    }

    if (low > high || high > length) {
        raise(mir::TrapKind::SliceRange);
        return;
    }

    const bool text = kind == sema::TypeKind::String || kind == sema::TypeKind::StringView;
    const auto splits = [&](std::uint64_t at) {
        constexpr std::uint8_t continuation_mask = 0xC0;
        constexpr std::uint8_t continuation = 0x80;
        return text && at < length &&
            (memory_.load<std::uint8_t>(start + at) & continuation_mask) == continuation;
    };
    if (splits(low) || splits(high)) {
        raise(mir::TrapKind::SliceRange);
        return;
    }

    const std::uint64_t stride = layouts_.size_of(element);
    memory_.store<std::uint64_t>(dest.address, start + (low * stride));
    memory_.store<std::uint64_t>(dest.address + 8, high - low);
}

}
