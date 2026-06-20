#include "exec/arithmetic/numeric.hpp"
#include "exec/machine.hpp"

namespace mosaic::interp {

void Machine::eval_cast(const mir::Cast& cast, Loc dest) {
    const Loc source = operand_loc(cast.operand, 0);
    if (!source.ok) {
        return;
    }

    switch (cast.kind) {
    case mir::CastKind::Coerce:
        eval_coerce(source, dest);
        return;
    case mir::CastKind::PtrToPtr:
    case mir::CastKind::RefToPtr:
    case mir::CastKind::PtrToInt:
    case mir::CastKind::IntToPtr:
        memory_.store_sized(dest.address, layouts_.size_of(dest.type), load_scalar(source));
        return;
    case mir::CastKind::EnumToInt: {
        const Layout layout = layouts_.of(source.type);
        const auto tag = memory_.load_sized(source.address, layout.tag_size);
        memory_.store_sized(dest.address, layouts_.size_of(dest.type), tag);
        return;
    }
    default:
        break;
    }

    if (!cast_number(cast.kind, source, dest) && running()) {
        fault("E-INTERP-CAST", "this cast is not defined for the operand types");
    }
}

bool Machine::cast_number(mir::CastKind kind, const Loc& source, Loc dest) {
    const sema::TypeKind from = types_.kind(source.type);
    const sema::TypeKind to = types_.kind(dest.type);
    const std::uint32_t size = layouts_.size_of(dest.type);

    switch (kind) {
    case mir::CastKind::IntToInt:
    case mir::CastKind::BoolToInt:
    case mir::CastKind::CharToInt:
        if (!sema::is_integer(to)) {
            return false;
        }
        memory_.store_sized(dest.address, size, load_signed(source));
        return true;
    case mir::CastKind::IntToFloat: {
        if (!sema::is_float(to)) {
            return false;
        }

        const std::uint64_t raw = load_signed(source);
        const double value = sema::is_signed(from)
            ? static_cast<double>(static_cast<std::int64_t>(raw))
            : static_cast<double>(raw);
        store_float(dest, value);
        return true;
    }
    case mir::CastKind::FloatToInt: {
        std::uint64_t out = 0;
        if (!sema::is_integer(to)) {
            return false;
        }

        if (!float_to_int(load_float(source), int_spec(to), out)) {
            reason_ = "float value does not fit in the target integer type";
            raise(mir::TrapKind::CastRange);
            return false;
        }
        memory_.store_sized(dest.address, size, out);
        return true;
    }
    case mir::CastKind::FloatToFloat:
        if (!sema::is_float(to)) {
            return false;
        }
        store_float(dest, load_float(source));
        return true;
    case mir::CastKind::IntToChar: {
        const std::uint64_t value = load_scalar(source);
        if (!valid_scalar(value)) {
            reason_ = "integer is not a valid Unicode scalar value";
            raise(mir::TrapKind::CastRange);
            return false;
        }
        memory_.store<std::uint32_t>(dest.address, static_cast<std::uint32_t>(value));
        return true;
    }
    default:
        return false;
    }
}

void Machine::eval_coerce(const Loc& source, Loc dest) {
    const sema::TypeKind from = types_.kind(source.type);
    const sema::TypeKind to = types_.kind(dest.type);
    const bool to_slice = to == sema::TypeKind::Slice || to == sema::TypeKind::SliceMut;

    if (from == sema::TypeKind::CStringView && to == sema::TypeKind::Raw) {
        const auto pointer = memory_.load<std::uint64_t>(source.address);
        memory_.store_sized(dest.address, layouts_.size_of(dest.type), pointer);
        return;
    }

    if (!to_slice) {
        copy_value(dest, source);
        return;
    }

    if (from == sema::TypeKind::Array) {
        memory_.store<std::uint64_t>(dest.address, source.address);
        memory_.store<std::uint64_t>(dest.address + 8, types_.array_length(source.type));
        return;
    }

    if (from != sema::TypeKind::Ref && from != sema::TypeKind::RefMut) {
        copy_value(dest, source);
        return;
    }

    const auto pointer = memory_.load<std::uint64_t>(source.address);
    const RType pointee = types_.inner(source.type);

    if (types_.kind(pointee) == sema::TypeKind::Array) {
        memory_.store<std::uint64_t>(dest.address, pointer);
        memory_.store<std::uint64_t>(dest.address + 8, types_.array_length(pointee));
        return;
    }

    memory_.copy(dest.address, pointer, layouts_.size_of(dest.type));
}

}
