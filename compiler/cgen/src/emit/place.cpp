#include <bit>

#include "emit/generator.hpp"

namespace mosaic::cgen {

Buffer& Generator::slot(std::uint32_t index) {
    while (slots_.size() <= index) {
        slots_.emplace_back();
    }
    return slots_[index];
}

std::string_view Generator::text(const Val& value) const {
    return slots_[value.slot].view();
}

bool Generator::is_flagged(mir::LocalId local) const {
    return frame_.flagged[local.value] != 0;
}

void Generator::mark_assigned(const mir::Place& place) {
    if (place.projections.empty() && is_flagged(place.local)) {
        body_ << "    d" << place.local.value << " = 1;\n";
    }
}

void Generator::flush_moves() {
    for (const std::uint32_t local : frame_.moved) {
        body_ << "    d" << local << " = 0;\n";
    }
    frame_.moved.clear();
}

IntKind Generator::int_kind(sema::TypeKind kind) const {
    if (kind == sema::TypeKind::Bool) {
        return IntKind{.bits = 8, .is_signed = false};
    }

    if (kind == sema::TypeKind::Char) {
        return IntKind{.bits = 32, .is_signed = false};
    }

    return IntKind{.bits = sema::integer_bits(kind), .is_signed = sema::is_signed(kind)};
}

void Generator::need_int(IntKind kind) {
    const std::uint32_t width = kind.bits == 8 ? 0 : kind.bits == 16 ? 1 : kind.bits == 32 ? 2 : 3;
    int_mask_ |= 1U << (width + (kind.is_signed ? 4U : 0U));
}

std::string_view Generator::int_suffix(IntKind kind) const {
    constexpr std::string_view signed_names[] = {"i8", "i16", "i32", "i64"};
    constexpr std::string_view unsigned_names[] = {"u8", "u16", "u32", "u64"};

    const std::size_t width = kind.bits == 8 ? 0 : kind.bits == 16 ? 1 : kind.bits == 32 ? 2 : 3;
    return kind.is_signed ? signed_names[width] : unsigned_names[width];
}

std::string_view Generator::int_name(IntKind kind, bool as_unsigned) const {
    constexpr std::string_view signed_names[] = {"int8_t", "int16_t", "int32_t", "int64_t"};
    constexpr std::string_view unsigned_names[] = {"uint8_t", "uint16_t", "uint32_t", "uint64_t"};

    const std::size_t width = kind.bits == 8 ? 0 : kind.bits == 16 ? 1 : kind.bits == 32 ? 2 : 3;
    return kind.is_signed && !as_unsigned ? signed_names[width] : unsigned_names[width];
}

void Generator::unsigned_cast(Buffer& out, const Val& value) {
    const sema::TypeKind kind = types_.kind(value.type);

    if (kind == sema::TypeKind::Ref || kind == sema::TypeKind::RefMut ||
        kind == sema::TypeKind::Raw) {
        out << "((uint64_t)(uintptr_t)(" << text(value) << "))";
        return;
    }

    if (sema::is_signed(kind)) {
        out << "((uint64_t)(" << int_name(int_kind(kind), true) << ")(" << text(value) << "))";
        return;
    }

    out << "((uint64_t)(" << text(value) << "))";
}

void Generator::wide_cast(Buffer& out, const Val& value) {
    const sema::TypeKind kind = types_.kind(value.type);

    if (sema::is_signed(kind)) {
        out << "((uint64_t)(int64_t)(" << text(value) << "))";
        return;
    }

    out << "((uint64_t)(" << text(value) << "))";
}

void Generator::index_text(Buffer& out, mir::LocalId local) {
    const RType type = frame_.locals[local.value];
    const sema::TypeKind kind = types_.kind(type);

    if (sema::is_signed(kind)) {
        out << "((uint64_t)(" << int_name(int_kind(kind), true) << ")l" << local.value << ")";
        return;
    }

    out << "((uint64_t)l" << local.value << ")";
}

void Generator::int_literal(Buffer& out, sema::TypeKind kind, std::uint64_t bits) const {
    const IntKind info = int_kind(kind);
    const std::uint64_t mask =
        info.bits >= 64 ? ~std::uint64_t{0} : (std::uint64_t{1} << info.bits) - 1;
    const std::uint64_t raw = bits & mask;

    if (!info.is_signed) {
        out << "UINT" << info.bits << "_C(" << raw << ")";
        return;
    }

    const std::uint64_t sign = std::uint64_t{1} << (info.bits - 1);
    if (raw < sign) {
        out << "INT" << info.bits << "_C(" << raw << ")";
        return;
    }

    if (raw == sign) {
        out << "INT" << info.bits << "_MIN";
        return;
    }

    out << "(INT" << info.bits << "_C(-" << ((~raw + 1) & mask) << "))";
}

Val Generator::local_val(mir::LocalId local, std::uint32_t slot_index) {
    Buffer& out = slot(slot_index);
    out.clear();
    out << 'l' << local.value;
    return Val{.slot = slot_index, .type = frame_.locals[local.value], .ok = true};
}

Val Generator::place_val(const mir::Place& place, std::uint32_t slot_index, bool address) {
    Val value = local_val(place.local, slot_index);
    Buffer& out = slot(slot_index);
    std::uint32_t variant = 0;

    for (const mir::Projection& projection : frame_.body->projections_of(place)) {
        const sema::TypeKind kind = types_.kind(value.type);

        switch (projection.kind) {
        case mir::ProjectionKind::Downcast:
            variant = projection.value;
            break;
        case mir::ProjectionKind::Field: {
            const interp::Layout layout = layouts_.of(value.type);
            const std::uint32_t chosen = layout.is_enum ? variant : 0;
            variant = 0;

            const bool known = layout.ok() && chosen < layout.variants &&
                projection.value < layouts_.field_count(layout, chosen);
            if (!known) {
                line_fault(
                    "E-INTERP-PROJECTION",
                    "field projection does not match the value layout"
                );
                return Val{};
            }

            const interp::Field field = layouts_.field(layout, chosen, projection.value);
            const sema::AdtInfo* info = kind == sema::TypeKind::Adt
                ? env_.typed.adts.find(sema::DefId{types_.node(value.type).a})
                : nullptr;

            if (address && info != nullptr && info->packed) {
                const std::string aggregate(out.view());
                out.clear();
                out << "(*(" << ctypes_.name(field.type) << "*)((uint8_t*)&" << aggregate << " + "
                    << field.offset << "))";
            } else {
                if (layout.is_enum) {
                    out << ".u.v" << chosen;
                }
                out << ".f" << projection.value;
            }
            value.type = field.type;
            break;
        }
        case mir::ProjectionKind::Deref: {
            const bool raw = kind == sema::TypeKind::Raw;
            if (!raw && kind != sema::TypeKind::Ref && kind != sema::TypeKind::RefMut) {
                line_fault("E-INTERP-PROJECTION", "dereference of a value that is not a pointer");
                return Val{};
            }

            if (raw) {
                body_ << "    mo_chk_nn(" << out.view() << ", " << location(frame_.last) << ");\n";
            }

            out.wrap("(*", ")");
            value.type = types_.inner(value.type);
            break;
        }
        case mir::ProjectionKind::Index: {
            const bool array = kind == sema::TypeKind::Array;
            const bool slice = kind == sema::TypeKind::Slice || kind == sema::TypeKind::SliceMut;
            const bool bytes = kind == sema::TypeKind::String ||
                kind == sema::TypeKind::StringView || kind == sema::TypeKind::CStringView ||
                kind == sema::TypeKind::ByteView;
            const sema::TypeKind position = types_.kind(frame_.locals[projection.value]);

            if ((!array && !slice && !bytes) || !sema::is_integer(position)) {
                line_fault("E-INTERP-PROJECTION", "indexing a value that is not an array or slice");
                return Val{};
            }

            scratch_.clear();
            index_text(scratch_, mir::LocalId{projection.value});

            body_ << "    mo_chk_ix(" << scratch_.view() << ", ";
            if (array) {
                body_ << "UINT64_C(" << types_.array_length(value.type) << ")";
            } else {
                body_ << out.view() << ".len";
            }
            body_ << ", " << location(frame_.last) << ");\n";

            out << (array ? ".v[" : ".ptr[") << scratch_.view() << ']';
            value.type = array ? types_.inner(value.type)
                : slice        ? types_.inner(value.type)
                               : types_.primitive(sema::TypeKind::U8);
            break;
        }
        }
    }

    return value;
}

Val Generator::operand_val(const mir::Operand& operand, std::uint32_t slot_index) {
    if (operand.kind == mir::OperandKind::Constant) {
        return constant_val(operand.constant, slot_index);
    }

    const Val value = place_val(operand.place, slot_index);
    if (!value.ok) {
        return value;
    }

    const bool plain = operand.place.projections.empty();
    if (operand.kind == mir::OperandKind::Move && plain && is_flagged(operand.place.local)) {
        frame_.moved.push_back(operand.place.local.value);
    }
    return value;
}

Val Generator::constant_val(mir::ConstId id, std::uint32_t slot_index) {
    const mir::Constant& constant = frame_.body->constant(id);
    const RType type = frame_.constants[id.value];

    if (!type.valid()) {
        line_fault("E-INTERP-TYPE", "a constant has no concrete runtime type");
        return Val{};
    }

    Buffer& out = slot(slot_index);
    out.clear();
    const sema::TypeKind kind = types_.kind(type);
    const Val value{.slot = slot_index, .type = type, .ok = true};

    switch (constant.kind) {
    case mir::ConstKind::Unit:
        out << '0';
        return value;
    case mir::ConstKind::Bool:
        out << (constant.bits != 0 ? '1' : '0');
        return value;
    case mir::ConstKind::Int:
        if (!sema::is_integer(kind) && kind != sema::TypeKind::Char) {
            line_fault("E-INTERP-TYPE", "an integer constant has a non-integer type");
            return Val{};
        }
        int_literal(out, kind, constant.bits);
        return value;
    case mir::ConstKind::Float: {
        const bool single = kind == sema::TypeKind::F32 || kind == sema::TypeKind::CFloat;
        out.float_literal(std::bit_cast<double>(constant.bits), single);
        return value;
    }
    case mir::ConstKind::Char:
        out << "UINT32_C(" << static_cast<std::uint32_t>(constant.bits) << ")";
        return value;
    case mir::ConstKind::Str: {
        const std::uint32_t number = string_static(frame_.body_index, id);
        if (kind == sema::TypeKind::Raw) {
            out << "((" << ctypes_.name(type) << ")mo_s" << number << ')';
        } else {
            out << "((mo_str){ mo_s" << number << ", UINT64_C(" << constant.text.count << ") })";
        }
        return value;
    }
    case mir::ConstKind::Null:
        out << "((" << ctypes_.name(type) << ")0)";
        return value;
    case mir::ConstKind::Item:
        return item_val(constant, type, slot_index);
    }
    return Val{};
}

Val Generator::item_val(const mir::Constant& constant, RType type, std::uint32_t slot_index) {
    const sema::Def& def = env_.package.defs[constant.def];
    Buffer& out = slot(slot_index);
    const Val value{.slot = slot_index, .type = type, .ok = true};

    const std::uint32_t body =
        constant.def.value < by_def_.size() ? by_def_[constant.def.value] : no_body;

    if (def.kind == sema::DefKind::Const) {
        if (body == no_body) {
            line_fault("E-INTERP-CONST", "a constant item has no evaluable body");
            return Val{};
        }

        out << "(*mo_cg" << const_accessor(body) << "())";
        return value;
    }

    if (!build_subst(constant.type_args)) {
        line_fault("E-INTERP-TYPE", "a generic argument has no concrete runtime type");
        return Val{};
    }

    if (body == no_body) {
        line_fault("E-INTERP-NO-BODY", "a function item has no body to run");
        return Val{};
    }

    out << "(&" << instance_name(instance(body, call_subst_)) << ')';
    return value;
}

}
