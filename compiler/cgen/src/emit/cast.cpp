#include "emit/generator.hpp"

namespace mosaic::cgen {

void Generator::emit_cast(const mir::Cast& cast, const Val& dest) {
    const Val source = operand_val(cast.operand, 1);
    if (!source.ok) {
        return;
    }

    const std::string_view name = ctypes_.name(dest.type);

    switch (cast.kind) {
    case mir::CastKind::Coerce:
        emit_coerce(source, dest);
        return;
    case mir::CastKind::PtrToPtr:
    case mir::CastKind::RefToPtr:
        body_ << "    " << text(dest) << " = (" << name << ")(" << text(source) << ");\n";
        return;
    case mir::CastKind::PtrToInt:
    case mir::CastKind::IntToPtr:
        body_ << "    " << text(dest) << " = (" << name << ")(uintptr_t)(" << text(source)
              << ");\n";
        return;
    case mir::CastKind::EnumToInt:
        body_ << "    " << text(dest) << " = (" << name << ")(" << text(source) << ".tag);\n";
        return;
    default:
        break;
    }

    if (!emit_number_cast(cast.kind, source, dest)) {
        line_fault("E-INTERP-CAST", "this cast is not defined for the operand types");
    }
}

bool Generator::emit_number_cast(mir::CastKind kind, const Val& source, const Val& dest) {
    const sema::TypeKind from = types_.kind(source.type);
    const sema::TypeKind to = types_.kind(dest.type);
    const std::string_view name = ctypes_.name(dest.type);
    const std::uint32_t where = location(frame_.last);

    switch (kind) {
    case mir::CastKind::IntToInt:
    case mir::CastKind::BoolToInt:
    case mir::CastKind::CharToInt: {
        const bool source_ok =
            sema::is_integer(from) || from == sema::TypeKind::Bool || from == sema::TypeKind::Char;
        if (!sema::is_integer(to) || !source_ok) {
            return false;
        }

        const IntKind info = int_kind(to);
        body_ << "    " << text(dest) << " = ";
        if (info.is_signed) {
            need_int(info);
            body_ << "mo_wrap_" << int_suffix(info) << '(';
            wide_cast(body_, source);
            body_ << ");\n";
        } else {
            body_ << '(' << name << ')';
            wide_cast(body_, source);
            body_ << ";\n";
        }
        return true;
    }
    case mir::CastKind::IntToFloat:
        if (!sema::is_float(to) || !sema::is_integer(from)) {
            return false;
        }
        body_ << "    " << text(dest) << " = (" << name << ")(double)("
              << (sema::is_signed(from) ? "int64_t" : "uint64_t") << ")(" << text(source) << ");\n";
        return true;
    case mir::CastKind::FloatToInt: {
        if (!sema::is_integer(to) || !sema::is_float(from)) {
            return false;
        }

        const IntKind info = int_kind(to);
        need_int(info);
        body_ << "    if (!mo_f2i_" << int_suffix(info) << "((double)(" << text(source) << "), &"
              << text(dest) << ")) {\n        mo_trap(\"cast_range\", \"cast out of range for the "
              << "target type\", " << where << ");\n    }\n";
        return true;
    }
    case mir::CastKind::FloatToFloat:
        if (!sema::is_float(to) || !sema::is_float(from)) {
            return false;
        }
        body_ << "    " << text(dest) << " = (" << name << ")(" << text(source) << ");\n";
        return true;
    case mir::CastKind::IntToChar:
        if (!sema::is_integer(from)) {
            return false;
        }
        body_ << "    " << text(dest) << " = mo_char(";
        unsigned_cast(body_, source);
        body_ << ", " << where << ");\n";
        return true;
    default:
        return false;
    }
}

void Generator::emit_coerce(const Val& source, const Val& dest) {
    const sema::TypeKind from = types_.kind(source.type);
    const sema::TypeKind to = types_.kind(dest.type);
    const bool to_slice = to == sema::TypeKind::Slice || to == sema::TypeKind::SliceMut;
    const auto view = [](sema::TypeKind kind) {
        return kind == sema::TypeKind::StringView || kind == sema::TypeKind::ByteView;
    };

    if (view(from) && view(to)) {
        body_ << "    " << text(dest) << " = (" << ctypes_.name(dest.type) << "){ " << text(source)
              << ".ptr, " << text(source) << ".len };\n";
        return;
    }

    if (from == sema::TypeKind::CStringView && to == sema::TypeKind::Raw) {
        body_ << "    " << text(dest) << " = (" << ctypes_.name(dest.type) << ")" << text(source)
              << ".ptr;\n";
        return;
    }

    if (!to_slice) {
        store(dest, source);
        return;
    }

    const std::string_view name = ctypes_.name(dest.type);

    if (from == sema::TypeKind::Array) {
        body_ << "    " << text(dest) << " = (" << name << "){ " << text(source) << ".v, UINT64_C("
              << types_.array_length(source.type) << ") };\n";
        return;
    }

    if (from != sema::TypeKind::Ref && from != sema::TypeKind::RefMut) {
        store(dest, source);
        return;
    }

    const RType pointee = types_.inner(source.type);
    if (types_.kind(pointee) == sema::TypeKind::Array) {
        body_ << "    " << text(dest) << " = (" << name << "){ (" << text(source)
              << ")->v, UINT64_C(" << types_.array_length(pointee) << ") };\n";
        return;
    }

    if (ctypes_.name(pointee) != name) {
        line_fault("E-INTERP-TYPE", "a coercion joins values of different runtime types");
        return;
    }
    body_ << "    " << text(dest) << " = *(" << text(source) << ");\n";
}

}
