#include "emit/generator.hpp"

namespace mosaic::cgen {

void Generator::emit_print(const mir::Call& call) {
    const std::span<const mir::Operand> args = frame_.body->operands_of(call.args);

    for (std::size_t i = 0; i < args.size(); ++i) {
        if (i != 0) {
            body_ << "    mo_print_sep();\n";
        }

        const Val value = operand_val(args[i], 2);
        if (!value.ok) {
            return;
        }
        emit_print_value(value);
    }

    body_ << "    mo_print_end();\n";
}

void Generator::emit_print_value(const Val& value) {
    const sema::TypeKind kind = types_.kind(value.type);
    const std::string_view argument = text(value);

    if (kind == sema::TypeKind::Bool) {
        body_ << "    mo_print_bool(" << argument << ");\n";
    } else if (kind == sema::TypeKind::Char) {
        body_ << "    mo_print_char(" << argument << ");\n";
    } else if (sema::is_integer(kind) && sema::is_signed(kind)) {
        body_ << "    mo_print_i64((int64_t)(" << argument << "));\n";
    } else if (sema::is_integer(kind)) {
        body_ << "    mo_print_u64((uint64_t)(" << argument << "));\n";
    } else if (kind == sema::TypeKind::F32 || kind == sema::TypeKind::CFloat) {
        body_ << "    mo_print_f32(" << argument << ");\n";
    } else if (sema::is_float(kind)) {
        body_ << "    mo_print_f64(" << argument << ");\n";
    } else if (kind == sema::TypeKind::String || kind == sema::TypeKind::StringView) {
        body_ << "    mo_print_str(" << argument << ");\n";
    } else {
        line_fault("E-INTERP-PRINT", "`print` cannot show a value of this type");
    }
}

}
