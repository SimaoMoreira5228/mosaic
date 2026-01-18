#include "emit/generator.hpp"

namespace mosaic::cgen {

namespace {

std::string_view symbol_of(mir::BinaryOp op) {
    switch (op) {
    case mir::BinaryOp::Add:
        return "+";
    case mir::BinaryOp::Sub:
        return "-";
    case mir::BinaryOp::Mul:
        return "*";
    case mir::BinaryOp::Div:
        return "/";
    case mir::BinaryOp::BitAnd:
        return "&";
    case mir::BinaryOp::BitOr:
        return "|";
    case mir::BinaryOp::BitXor:
        return "^";
    case mir::BinaryOp::Eq:
        return "==";
    case mir::BinaryOp::Ne:
        return "!=";
    case mir::BinaryOp::Lt:
        return "<";
    case mir::BinaryOp::Le:
        return "<=";
    case mir::BinaryOp::Gt:
        return ">";
    case mir::BinaryOp::Ge:
        return ">=";
    default:
        return "?";
    }
}

std::string_view helper_of(mir::BinaryOp op) {
    switch (op) {
    case mir::BinaryOp::Add:
        return "add";
    case mir::BinaryOp::Sub:
        return "sub";
    case mir::BinaryOp::Mul:
        return "mul";
    case mir::BinaryOp::Div:
        return "div";
    case mir::BinaryOp::Rem:
        return "rem";
    case mir::BinaryOp::Shl:
        return "shl";
    default:
        return "shr";
    }
}

}

void Generator::emit_binary(const mir::Binary& binary, const Val& dest) {
    const Val lhs = operand_val(binary.lhs, 1);
    if (!lhs.ok) {
        return;
    }

    const Val rhs = operand_val(binary.rhs, 2);
    if (!rhs.ok) {
        return;
    }

    bool handled = false;
    if (mir::is_comparison(binary.op)) {
        handled = emit_compare(binary.op, lhs, rhs, dest);
    } else if (sema::is_float(types_.kind(lhs.type))) {
        handled = emit_float_binary(binary.op, lhs, rhs, dest);
    } else {
        handled = emit_int_binary(binary.op, lhs, rhs, dest, {});
    }

    if (!handled) {
        line_fault("E-INTERP-OPERATOR", "this operator is not defined for the operand types");
    }
}

bool Generator::emit_float_binary(
    mir::BinaryOp op,
    const Val& lhs,
    const Val& rhs,
    const Val& dest
) {
    const bool arithmetic = op == mir::BinaryOp::Add || op == mir::BinaryOp::Sub ||
        op == mir::BinaryOp::Mul || op == mir::BinaryOp::Div || op == mir::BinaryOp::Rem;
    if (!arithmetic) {
        return false;
    }

    if (op == mir::BinaryOp::Rem) {
        const sema::TypeKind kind = types_.kind(lhs.type);
        const bool single = kind == sema::TypeKind::F32 || kind == sema::TypeKind::CFloat;
        body_ << "    " << text(dest) << " = " << (single ? "fmodf(" : "fmod(") << text(lhs) << ", "
              << text(rhs) << ");\n";
        return true;
    }

    body_ << "    " << text(dest) << " = (" << text(lhs) << ") " << symbol_of(op) << " ("
          << text(rhs) << ");\n";
    return true;
}

bool Generator::emit_int_binary(
    mir::BinaryOp op,
    const Val& lhs,
    const Val& rhs,
    const Val& dest,
    std::string_view failure
) {
    const sema::TypeKind kind = types_.kind(lhs.type);
    const bool integral = sema::is_integer(kind) || kind == sema::TypeKind::Bool;
    if (!integral) {
        return false;
    }

    const IntKind info = int_kind(kind);
    const std::string_view suffix = int_suffix(info);
    const std::string_view dest_name = ctypes_.name(dest.type);

    if (op == mir::BinaryOp::BitAnd || op == mir::BinaryOp::BitOr || op == mir::BinaryOp::BitXor) {
        body_ << "    " << text(dest) << " = (" << dest_name << ")((" << text(lhs) << ") "
              << symbol_of(op) << " (" << text(rhs) << "));\n";
        return true;
    }

    need_int(info);

    if (failure.empty() &&
        (op == mir::BinaryOp::Add || op == mir::BinaryOp::Sub || op == mir::BinaryOp::Mul)) {
        Buffer left;
        Buffer right;
        const auto widen = [&](Buffer& out, const Val& value) {
            out << (info.is_signed ? "((uint64_t)(int64_t)(" : "((uint64_t)(") << text(value)
                << "))";
        };
        widen(left, lhs);
        widen(right, rhs);

        body_ << "    " << text(dest) << " = mo_wrap_" << suffix << '(' << left.view() << ' '
              << symbol_of(op) << ' ' << right.view() << ");\n";
        return true;
    }

    const bool shift = op == mir::BinaryOp::Shl || op == mir::BinaryOp::Shr;
    body_ << "    if (!mo_" << helper_of(op) << '_' << suffix << '(' << text(lhs) << ", ";

    if (shift) {
        if (sema::is_signed(types_.kind(rhs.type))) {
            body_ << "(int64_t)(" << text(rhs) << ")";
        } else {
            body_ << "mo_amount((uint64_t)(" << text(rhs) << "))";
        }
    } else {
        body_ << text(rhs);
    }

    body_ << ", &" << text(dest) << ")) {\n";
    if (failure.empty()) {
        body_ << "        mo_trap(\"overflow\", \"arithmetic overflow\", " << location(frame_.last)
              << ");\n";
    } else {
        body_ << "        " << failure << "\n";
    }
    body_ << "    }\n";
    return true;
}

bool Generator::emit_compare(mir::BinaryOp op, const Val& lhs, const Val& rhs, const Val& dest) {
    const sema::TypeKind kind = types_.kind(lhs.type);

    if (is_scalar_equal(kind)) {
        body_ << "    " << text(dest) << " = (" << text(lhs) << ") " << symbol_of(op) << " ("
              << text(rhs) << ");\n";
        return true;
    }

    if (op == mir::BinaryOp::Eq || op == mir::BinaryOp::Ne) {
        body_ << "    " << text(dest) << " = " << (op == mir::BinaryOp::Eq ? "" : "!")
              << eq_call(lhs.type, text(lhs), text(rhs)) << ";\n";
        return true;
    }

    const bool words = kind == sema::TypeKind::String || kind == sema::TypeKind::StringView;
    if (!words) {
        return false;
    }

    body_ << "    " << text(dest) << " = mo_str_cmp(" << text(lhs) << ", " << text(rhs) << ") "
          << symbol_of(op) << " 0;\n";
    return true;
}

void Generator::emit_checked(const mir::Checked& checked) {
    const Val dest = place_val(checked.dest, 0);
    if (!dest.ok) {
        return;
    }

    const Val lhs = operand_val(checked.lhs, 1);
    if (!lhs.ok) {
        return;
    }

    const Val rhs = operand_val(checked.rhs, 2);
    if (!rhs.ok) {
        return;
    }

    bool handled = false;
    if (sema::is_float(types_.kind(lhs.type))) {
        handled = emit_float_binary(checked.op, lhs, rhs, dest);
    } else {
        Buffer failure;
        if (checked.trap.valid()) {
            failure << "goto bb" << checked.trap.value << ';';
        } else {
            failure << "mo_trap(\"overflow\", \"arithmetic overflow\", " << location(frame_.last)
                    << ");";
        }
        handled = mir::is_checkable(checked.op) &&
            emit_int_binary(checked.op, lhs, rhs, dest, failure.view());
    }

    if (!handled) {
        line_fault("E-INTERP-OPERATOR", "this operator is not defined for the operand types");
        return;
    }

    flush_moves();
    mark_assigned(checked.dest);
    body_ << "    goto bb" << checked.target.value << ";\n";
}

}
