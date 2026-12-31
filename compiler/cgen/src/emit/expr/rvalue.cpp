#include <algorithm>
#include <type_traits>
#include <variant>

#include "emit/generator.hpp"

namespace mosaic::cgen {

namespace {

bool is_pointer(sema::TypeKind kind) {
    return kind == sema::TypeKind::Ref || kind == sema::TypeKind::RefMut ||
        kind == sema::TypeKind::Raw;
}

bool is_text(sema::TypeKind kind) {
    return kind == sema::TypeKind::String || kind == sema::TypeKind::StringView ||
        kind == sema::TypeKind::CStringView;
}

bool is_byte_view(sema::TypeKind kind) {
    return kind == sema::TypeKind::ByteView;
}

bool is_slice_kind(sema::TypeKind kind) {
    return kind == sema::TypeKind::Slice || kind == sema::TypeKind::SliceMut;
}

}

void Generator::emit_assign(const mir::Assign& assign) {
    const Val dest = place_val(assign.dest, 0);
    if (!dest.ok) {
        return;
    }

    emit_rvalue(assign.value, dest);
    flush_moves();
    mark_assigned(assign.dest);
}

void Generator::emit_rvalue(const mir::Rvalue& value, const Val& dest) {
    std::visit(
        [&](const auto& data) {
            using T = std::decay_t<decltype(data)>;

            if constexpr (std::is_same_v<T, mir::Use>) {
                emit_use(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Binary>) {
                emit_binary(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Unary>) {
                emit_unary(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Cast>) {
                emit_cast(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Aggregate>) {
                emit_aggregate(data, dest);
            } else if constexpr (std::is_same_v<T, mir::ArrayRepeat>) {
                emit_array_repeat(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Borrow>) {
                emit_borrow(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Discriminant>) {
                emit_discriminant(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Len>) {
                emit_len(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Subslice>) {
                emit_subslice(data, dest);
            } else if constexpr (std::is_same_v<T, mir::ViewParts>) {
                const Val pointer = operand_val(data.pointer, 1);
                const Val length = operand_val(data.length, 2);
                if (pointer.ok && length.ok) {
                    body_ << "    " << text(dest) << " = (" << ctypes_.name(dest.type)
                          << "){ (void*)" << text(pointer) << ", (uint64_t)" << text(length)
                          << " };\n";
                }
            } else if constexpr (std::is_same_v<T, mir::CStringRaw>) {
                const Val operand = operand_val(data.operand, 1);
                if (operand.ok && data.op == mir::CStringRawOp::FromRaw) {
                    body_ << "    " << text(dest) << " = (" << ctypes_.name(dest.type)
                          << "){ (uint8_t*)" << text(operand) << ", (uint64_t)strlen((const char*)"
                          << text(operand) << ") };\n";
                } else if (operand.ok) {
                    body_ << "    " << text(dest) << " = (" << ctypes_.name(dest.type) << ")("
                          << text(operand) << ").ptr;\n";
                }
            } else if constexpr (std::is_same_v<T, mir::SizeOf>) {
                const RType type = convert(*frame_.body, data.type, frame_.subst);
                body_ << "    " << text(dest) << " = UINT64_C(" << layouts_.size_of(type) << ");\n";
            } else if constexpr (std::is_same_v<T, mir::AlignOf>) {
                const RType type = convert(*frame_.body, data.type, frame_.subst);
                body_ << "    " << text(dest) << " = UINT64_C(" << layouts_.of(type).align
                      << ");\n";
            } else if constexpr (std::is_same_v<T, mir::Zero>) {
                body_ << "    memset(&" << text(dest) << ", 0, " << layouts_.size_of(dest.type)
                      << ");\n";
            } else if constexpr (std::is_same_v<T, mir::ConstGeneric>) {
                const RType type = convert(*frame_.body, data.type, frame_.subst);
                if (types_.kind(type) == sema::TypeKind::Const) {
                    body_ << "    " << text(dest) << " = (" << ctypes_.name(dest.type)
                          << ")UINT64_C(" << types_.const_bits(type) << ");\n";
                }
            } else if constexpr (std::is_same_v<T, mir::EarlyPending>) {
                body_ << "    " << text(dest) << " = (" << ctypes_.name(dest.type)
                      << ")(mo_early_pending());\n";
            } else if constexpr (std::is_same_v<T, mir::EarlySlot>) {
                body_ << "    " << text(dest) << " = (" << ctypes_.name(dest.type)
                      << ")(mo_early_slot_value());\n";
            } else if constexpr (std::is_same_v<T, mir::EarlySet>) {
                body_ << "    mo_early_set();\n";
            } else if constexpr (std::is_same_v<T, mir::EarlyEnter>) {
                const Val flag = operand_val(data.flag, 1);
                const Val slot = operand_val(data.slot, 2);
                if (!flag.ok || !slot.ok) {
                    return;
                }

                const Val previous_flag = place_val(data.previous_flag, 3);
                const Val previous_slot = place_val(data.previous_slot, 4);
                body_ << "    mo_early_enter((uint8_t*)" << text(flag) << ", (void*)" << text(slot)
                      << ", &" << text(previous_flag) << ", (void**)&" << text(previous_slot)
                      << ");\n";
            } else if constexpr (std::is_same_v<T, mir::EarlyLeave>) {
                const Val previous_flag = place_val(data.previous_flag, 1);
                const Val previous_slot = place_val(data.previous_slot, 2);
                body_ << "    mo_early_leave(&" << text(previous_flag) << ", (void**)&"
                      << text(previous_slot) << ");\n";
            } else if constexpr (std::is_same_v<T, mir::SetTrapHandler>) {
                const Val handler = operand_val(data.handler, 1);
                if (handler.ok) {
                    body_ << "    mo_trap_handler = (void (*)(mo_str, mo_str, mo_str, "
                             "uint32_t))"
                          << text(handler) << ";\n";
                }
            } else if constexpr (std::is_same_v<T, mir::RawMemory>) {
                emit_raw_memory(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Thread>) {
                emit_thread(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Channel>) {
                emit_channel(data, dest);
            } else if constexpr (std::is_same_v<T, mir::Atomic>) {
                const Val pointer = operand_val(data.pointer, 1);
                if (!pointer.ok) {
                    return;
                }

                const Val argument =
                    data.op == mir::AtomicOp::Load ? Val{} : operand_val(data.value, 2);
                if (data.op != mir::AtomicOp::Load && !argument.ok) {
                    return;
                }

                const RType element = convert(*frame_.body, data.type, frame_.subst);
                const std::string_view name = ctypes_.name(element);
                uses_atomics_ = true;

                if (options_.profile == CProfile::Portable) {
                    const auto atomic_pointer = [&]() {
                        body_ << "        _Atomic(" << name << ")* mo_atomic_ptr = (_Atomic("
                              << name << ")*)(" << text(pointer) << ");\n";
                    };

                    switch (data.op) {
                    case mir::AtomicOp::Load:
                        body_ << "    {\n";
                        atomic_pointer();
                        body_ << "        " << text(dest)
                              << " = atomic_load_explicit(mo_atomic_ptr, memory_order_seq_cst);\n"
                              << "    }\n";
                        break;
                    case mir::AtomicOp::Store:
                        body_ << "    {\n";
                        atomic_pointer();
                        body_ << "        atomic_store_explicit(mo_atomic_ptr, " << text(argument)
                              << ", memory_order_seq_cst);\n"
                              << "    }\n";
                        break;
                    case mir::AtomicOp::Swap:
                        body_ << "    {\n";
                        atomic_pointer();
                        body_ << "        " << text(dest)
                              << " = atomic_exchange_explicit(mo_atomic_ptr, " << text(argument)
                              << ", memory_order_seq_cst);\n"
                              << "    }\n";
                        break;
                    case mir::AtomicOp::CompareExchange: {
                        const Val expected = operand_val(data.expected, 3);
                        if (!expected.ok) {
                            return;
                        }

                        body_ << "    {\n";
                        atomic_pointer();
                        body_ << "        " << name << " mo_atomic_expected = " << text(expected)
                              << ";\n"
                              << "        atomic_compare_exchange_strong_explicit(mo_atomic_ptr, "
                                 "&mo_atomic_expected, "
                              << text(argument)
                              << ", memory_order_seq_cst, memory_order_seq_cst);\n"
                              << "        " << text(dest) << " = mo_atomic_expected;\n"
                              << "    }\n";
                        break;
                    }
                    case mir::AtomicOp::FetchAdd:
                    case mir::AtomicOp::FetchSub:
                    case mir::AtomicOp::FetchAnd:
                    case mir::AtomicOp::FetchOr:
                    case mir::AtomicOp::FetchXor: {
                        std::string_view helper = "atomic_fetch_add_explicit";
                        if (data.op == mir::AtomicOp::FetchSub) {
                            helper = "atomic_fetch_sub_explicit";
                        } else if (data.op == mir::AtomicOp::FetchAnd) {
                            helper = "atomic_fetch_and_explicit";
                        } else if (data.op == mir::AtomicOp::FetchOr) {
                            helper = "atomic_fetch_or_explicit";
                        } else if (data.op == mir::AtomicOp::FetchXor) {
                            helper = "atomic_fetch_xor_explicit";
                        }

                        body_ << "    {\n";
                        atomic_pointer();
                        body_ << "        " << text(dest) << " = " << helper << "(mo_atomic_ptr, "
                              << text(argument) << ", memory_order_seq_cst);\n"
                              << "    }\n";
                        break;
                    }
                    }
                } else {
                    switch (data.op) {
                    case mir::AtomicOp::Load:
                        body_ << "    " << text(dest) << " = __atomic_load_n(" << text(pointer)
                              << ", __ATOMIC_SEQ_CST);\n";
                        break;
                    case mir::AtomicOp::Store:
                        body_ << "    __atomic_store_n(" << text(pointer) << ", " << text(argument)
                              << ", __ATOMIC_SEQ_CST);\n";
                        break;
                    case mir::AtomicOp::Swap:
                        body_ << "    " << text(dest) << " = __atomic_exchange_n(" << text(pointer)
                              << ", " << text(argument) << ", __ATOMIC_SEQ_CST);\n";
                        break;
                    case mir::AtomicOp::CompareExchange: {
                        const Val expected = operand_val(data.expected, 3);
                        if (!expected.ok) {
                            return;
                        }

                        body_ << "    {\n        " << name << " mo_expected = " << text(expected)
                              << ";\n        __atomic_compare_exchange_n(" << text(pointer)
                              << ", &mo_expected, " << text(argument)
                              << ", 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);\n        " << text(dest)
                              << " = mo_expected;\n    }\n";
                        break;
                    }
                    case mir::AtomicOp::FetchAdd:
                    case mir::AtomicOp::FetchSub:
                    case mir::AtomicOp::FetchAnd:
                    case mir::AtomicOp::FetchOr:
                    case mir::AtomicOp::FetchXor: {
                        std::string_view helper = "__atomic_fetch_add";
                        if (data.op == mir::AtomicOp::FetchSub) {
                            helper = "__atomic_fetch_sub";
                        } else if (data.op == mir::AtomicOp::FetchAnd) {
                            helper = "__atomic_fetch_and";
                        } else if (data.op == mir::AtomicOp::FetchOr) {
                            helper = "__atomic_fetch_or";
                        } else if (data.op == mir::AtomicOp::FetchXor) {
                            helper = "__atomic_fetch_xor";
                        }

                        body_ << "    " << text(dest) << " = " << helper << '(' << text(pointer)
                              << ", " << text(argument) << ", __ATOMIC_SEQ_CST);\n";
                        break;
                    }
                    }
                }
            } else {
                line_fault(
                    "E-INTERP-UNSUPPORTED",
                    "the program uses a construct that MIR cannot express yet"
                );
            }
        },
        value
    );
}

void Generator::emit_raw_memory(const mir::RawMemory& memory, const Val& dest) {
    const Val pointer = operand_val(memory.pointer, 1);
    if (!pointer.ok) {
        return;
    }

    const RType element = convert(*frame_.body, memory.type, frame_.subst);
    const std::string_view name = ctypes_.name(element);

    if (memory.op == mir::RawMemoryOp::Read) {
        body_ << "    memcpy(&" << text(dest) << ", " << text(pointer) << ", sizeof(" << name
              << "));\n";
        return;
    }

    const Val argument = operand_val(memory.value, 2);
    if (!argument.ok) {
        return;
    }

    if (memory.op == mir::RawMemoryOp::Write) {
        body_ << "    memcpy(" << text(pointer) << ", &" << text(argument) << ", sizeof(" << name
              << "));\n";
        return;
    }

    const Val count = operand_val(memory.count, 3);
    if (!count.ok) {
        return;
    }

    body_ << "    memmove(" << text(pointer) << ", " << text(argument) << ", sizeof(" << name
          << ") * (size_t)" << text(count) << ");\n";
}

void Generator::store(const Val& dest, const Val& source) {
    const std::string_view dest_name = ctypes_.name(dest.type);
    const std::string_view source_name = ctypes_.name(source.type);

    if (dest_name == source_name) {
        body_ << "    " << text(dest) << " = " << text(source) << ";\n";
        return;
    }

    if (is_pointer(types_.kind(dest.type)) && is_pointer(types_.kind(source.type))) {
        body_ << "    " << text(dest) << " = (" << dest_name << ")(" << text(source) << ");\n";
        return;
    }

    line_fault("E-INTERP-TYPE", "a copy joins values of different runtime types");
}

void Generator::emit_use(const mir::Use& use, const Val& dest) {
    const Val source = operand_val(use.operand, 1);
    if (!source.ok) {
        return;
    }

    store(dest, source);
}

void Generator::emit_aggregate(const mir::Aggregate& aggregate, const Val& dest) {
    const interp::Layout layout = layouts_.of(dest.type);
    if (!layout.ok()) {
        line_fault("E-INTERP-TYPE", "an aggregate has no concrete runtime layout");
        return;
    }

    const std::span<const mir::Operand> operands = frame_.body->operands_of(aggregate.operands);
    const bool array = aggregate.kind == mir::AggregateKind::Array;
    const std::uint32_t variant =
        aggregate.kind == mir::AggregateKind::Variant ? aggregate.variant : 0;

    if (!array && variant >= layout.variants) {
        line_fault("E-INTERP-TYPE", "an aggregate names a variant the type does not have");
        return;
    }

    if (!array && layout.is_union) {
        if (operands.size() != 1 || aggregate.field >= layouts_.field_count(layout, variant)) {
            line_fault("E-INTERP-TYPE", "a union initializer must name exactly one field");
            return;
        }

        if (!operand_val(operands[0], 1).ok) {
            return;
        }

        body_ << "    " << text(dest) << " = (" << ctypes_.name(dest.type) << "){ .f"
              << aggregate.field << " = " << slots_[1].view() << " };\n";
        return;
    }

    if (array && operands.empty()) {
        body_ << "    (void)(" << text(dest) << ");\n";
        return;
    }

    const std::size_t count = array
        ? operands.size()
        : std::min<std::size_t>(operands.size(), layouts_.field_count(layout, variant));

    for (std::size_t i = 0; i < count; ++i) {
        if (!operand_val(operands[i], static_cast<std::uint32_t>(1 + i)).ok) {
            return;
        }
    }

    body_ << "    " << text(dest) << " = (" << ctypes_.name(dest.type) << "){ ";

    if (array) {
        body_ << "{ ";
    } else if (layout.is_enum) {
        body_ << ".tag = " << variant;
        if (count != 0) {
            body_ << ", .u.v" << variant << " = { ";
        }
    } else if (count == 0) {
        body_ << '0';
    }

    for (std::size_t i = 0; i < count; ++i) {
        body_ << (i == 0 ? "" : ", ") << slots_[1 + i].view();
    }

    if (array || (layout.is_enum && count != 0)) {
        body_ << " }";
    }
    body_ << " };\n";
}

void Generator::emit_array_repeat(const mir::ArrayRepeat& repeat, const Val& dest) {
    if (!dest.ok) {
        return;
    }
    const Val source = operand_val(repeat.value, 1);
    if (!source.ok) {
        return;
    }
    const std::uint64_t count = types_.array_length(dest.type);
    if (count == 0) {
        body_ << "    (void)(" << text(dest) << ");\n";
        body_ << "    (void)(" << text(source) << ");\n";
        return;
    }
    const RType element = types_.inner(dest.type);
    const std::uint32_t stride = layouts_.size_of(element);
    body_ << "    {\n";
    if (types_.kind(element) == sema::TypeKind::Array) {
        body_ << "        " << ctypes_.name(element) << " mo_repeat_value;\n";
        body_ << "        memcpy(&mo_repeat_value, &(" << text(source) << "), " << stride << ");\n";
        body_ << "        for (uint64_t mo_repeat_index = 0; mo_repeat_index < UINT64_C(" << count
              << "); ++mo_repeat_index) {\n";
        body_ << "            memcpy(&(" << text(dest) << ").v[mo_repeat_index], &mo_repeat_value, "
              << stride << ");\n";
        body_ << "        }\n";
    } else {
        body_ << "        " << ctypes_.name(element) << " mo_repeat_value = " << text(source)
              << ";\n";
        body_ << "        for (uint64_t mo_repeat_index = 0; mo_repeat_index < UINT64_C(" << count
              << "); ++mo_repeat_index) {\n";
        body_ << "            (" << text(dest) << ").v[mo_repeat_index] = mo_repeat_value;\n";
        body_ << "        }\n";
    }
    body_ << "    }\n";
}

void Generator::emit_borrow(const mir::Borrow& borrow, const Val& dest) {
    const Val target = place_val(borrow.place, 1, true);
    if (!target.ok) {
        return;
    }

    body_ << "    " << text(dest) << " = (" << ctypes_.name(dest.type) << ")&" << text(target)
          << ";\n";
}

void Generator::emit_discriminant(const mir::Discriminant& discriminant, const Val& dest) {
    const Val target = place_val(discriminant.place, 1);
    if (!target.ok) {
        return;
    }

    const interp::Layout layout = layouts_.of(target.type);
    body_ << "    " << text(dest) << " = (" << ctypes_.name(dest.type) << ")";
    if (layout.is_enum) {
        body_ << text(target) << ".tag;\n";
    } else {
        body_ << "0;\n";
    }
}

void Generator::emit_len(const mir::Len& len, const Val& dest) {
    Val target = place_val(len.place, 1);
    if (!target.ok) {
        return;
    }

    Buffer& out = slot(1);
    while (types_.kind(target.type) == sema::TypeKind::Ref ||
           types_.kind(target.type) == sema::TypeKind::RefMut) {
        out.wrap("(*", ")");
        target.type = types_.inner(target.type);
    }

    const sema::TypeKind kind = types_.kind(target.type);
    body_ << "    " << text(dest) << " = (" << ctypes_.name(dest.type) << ")";

    if (kind == sema::TypeKind::Array) {
        body_ << "UINT64_C(" << types_.array_length(target.type) << ");\n";
    } else if (is_slice_kind(kind) || is_text(kind) || is_byte_view(kind)) {
        body_ << text(target) << ".len;\n";
    } else {
        body_.clear();
        line_fault(
            "E-INTERP-PROJECTION",
            "length of a value that is not an array, slice or string"
        );
    }
}

void Generator::emit_subslice(const mir::Subslice& subslice, const Val& dest) {
    const Val target = place_val(subslice.place, 1);
    if (!target.ok) {
        return;
    }

    const Val lower = operand_val(subslice.lower, 2);
    if (!lower.ok) {
        return;
    }

    const Val upper = operand_val(subslice.upper, 3);
    if (!upper.ok) {
        return;
    }

    const sema::TypeKind kind = types_.kind(target.type);
    const bool array = kind == sema::TypeKind::Array;
    const bool bytes = is_text(kind);

    if (!array && !bytes && !is_slice_kind(kind) && !is_byte_view(kind)) {
        line_fault("E-INTERP-PROJECTION", "slicing a value that is not an array, slice or string");
        return;
    }

    Buffer pointer;
    Buffer length;
    if (array) {
        pointer << text(target) << ".v";
        length << "UINT64_C(" << types_.array_length(target.type) << ")";
    } else {
        pointer << text(target) << ".ptr";
        length << text(target) << ".len";
    }

    const std::uint32_t where = location(frame_.last);
    body_ << "    {\n        uint64_t lo = ";
    unsigned_cast(body_, lower);
    body_ << ";\n        uint64_t hi = ";
    unsigned_cast(body_, upper);
    body_ << ";\n";

    if (bytes) {
        body_ << "        mo_chk_str(" << pointer.view() << ", lo, hi, " << length.view() << ", "
              << where << ");\n";
    } else {
        body_ << "        mo_chk_slice(lo, hi, " << length.view() << ", " << where << ");\n";
    }

    body_ << "        " << text(dest) << " = (" << ctypes_.name(dest.type) << "){ "
          << pointer.view() << " + lo, hi - lo };\n    }\n";
}

void Generator::emit_unary(const mir::Unary& unary, const Val& dest) {
    const Val operand = operand_val(unary.operand, 1);
    if (!operand.ok) {
        return;
    }

    const sema::TypeKind kind = types_.kind(operand.type);

    if (unary.op == mir::UnaryOp::Not && kind == sema::TypeKind::Bool) {
        body_ << "    " << text(dest) << " = !(" << text(operand) << ");\n";
        return;
    }

    if (unary.op == mir::UnaryOp::Negate && sema::is_float(kind)) {
        body_ << "    " << text(dest) << " = -(" << text(operand) << ");\n";
        return;
    }

    if (unary.op == mir::UnaryOp::Sqrt && sema::is_float(kind)) {
        body_ << "    " << text(dest) << " = sqrt(" << text(operand) << ");\n";
        return;
    }

    if (!sema::is_integer(kind)) {
        line_fault("E-INTERP-OPERATOR", "this operator is not defined for the operand type");
        return;
    }

    if (unary.op == mir::UnaryOp::BitNot) {
        body_ << "    " << text(dest) << " = (" << ctypes_.name(dest.type) << ")(~("
              << text(operand) << "));\n";
        return;
    }

    if (unary.op != mir::UnaryOp::Negate) {
        line_fault("E-INTERP-OPERATOR", "this operator is not defined for the operand type");
        return;
    }

    const IntKind info = int_kind(kind);
    need_int(info);
    body_ << "    if (!mo_neg_" << int_suffix(info) << '(' << text(operand) << ", &" << text(dest)
          << ")) {\n        mo_trap(\"overflow\", \"arithmetic overflow\", "
          << location(frame_.last) << ");\n    }\n";
}

}
