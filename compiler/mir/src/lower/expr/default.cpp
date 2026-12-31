#include <bit>
#include <optional>
#include <string_view>
#include <variant>

#include "lower/lowerer.hpp"

namespace mosaic::mir {

namespace {

bool numeric_literal(const front::Literal& literal) {
    return literal.kind == front::LiteralKind::Integer || literal.kind == front::LiteralKind::Float;
}

}

std::optional<Constant> FunctionLowerer::default_constant(
    const sema::FnSig& sig,
    const front::Param& param,
    sema::TypeRef target,
    base::Span call_span
) {
    if (!param.default_value.valid()) {
        return std::nullopt;
    }

    const front::Ast& owner = package_.ast(sig.unit);
    const front::ExprId expr = param.default_value;
    const front::ExprData& data = owner.exprs[expr].data;

    const auto literal_constant_for = [&](const front::Literal& literal, bool negated) {
        Constant constant{.type = target};
        switch (literal.kind) {
        case front::LiteralKind::Integer:
            if (sema::is_float(kind(target))) {
                const double value = static_cast<double>(literal.integer());
                constant.kind = ConstKind::Float;
                constant.bits = std::bit_cast<std::uint64_t>(negated ? -value : value);
            } else {
                constant.kind = ConstKind::Int;
                constant.bits = negated ? 0 - literal.integer() : literal.integer();
            }
            break;
        case front::LiteralKind::Float: {
            constant.kind = ConstKind::Float;
            const double value = literal.real();
            constant.bits = std::bit_cast<std::uint64_t>(negated ? -value : value);
            break;
        }
        case front::LiteralKind::String:
        case front::LiteralKind::CString:
            constant.kind = ConstKind::Str;
            constant.text = builder_.add_text(owner.strings[literal.bytes()]);
            break;
        case front::LiteralKind::Char:
            constant.kind = ConstKind::Char;
            constant.bits = literal.scalar();
            break;
        case front::LiteralKind::True:
        case front::LiteralKind::False:
            constant.kind = ConstKind::Bool;
            constant.bits = literal.kind == front::LiteralKind::True ? 1U : 0U;
            break;
        case front::LiteralKind::Null:
            constant.kind = ConstKind::Null;
            break;
        }
        return constant;
    };

    if (const auto* literal = std::get_if<front::LiteralExpr>(&data)) {
        return literal_constant_for(literal->literal, false);
    }

    if (const auto* unary = std::get_if<front::UnaryExpr>(&data)) {
        if (unary->op != front::UnaryOp::Negate) {
            return std::nullopt;
        }
        const auto* literal = std::get_if<front::LiteralExpr>(&owner.exprs[unary->operand].data);
        if (literal == nullptr || !numeric_literal(literal->literal)) {
            return std::nullopt;
        }
        return literal_constant_for(literal->literal, true);
    }

    if (std::holds_alternative<front::NameExpr>(data)) {
        const sema::Resolution& resolution = ctx_.resolved.units[sig.unit].of(expr);
        if (resolution.kind != sema::ResKind::Item) {
            return std::nullopt;
        }
        const sema::DefId def{resolution.id};
        if (package_.defs[def].kind != sema::DefKind::Const) {
            return std::nullopt;
        }
        return Constant{.kind = ConstKind::Item, .type = target, .def = def};
    }

    if (const auto* call = std::get_if<front::CallExpr>(&data)) {
        if (call->block.valid() || !call->args.empty()) {
            return std::nullopt;
        }
        if (!std::holds_alternative<front::NameExpr>(owner.exprs[call->callee].data)) {
            return std::nullopt;
        }
        const sema::Resolution& resolution = ctx_.resolved.units[sig.unit].of(call->callee);
        if (resolution.kind != sema::ResKind::Builtin) {
            return std::nullopt;
        }
        const sema::DefId def{resolution.id};
        if (sema::builtin_kind(package_.defs[def]) != sema::BuiltinKind::Function) {
            return std::nullopt;
        }
        const std::string_view name = text(package_.defs[def].name);
        Constant constant{.type = target};
        if (name == "target_os") {
            constant.kind = ConstKind::Str;
            constant.text = builder_.add_text(ctx_.target.os_name());
        } else if (name == "target_arch") {
            constant.kind = ConstKind::Str;
            constant.text = builder_.add_text(ctx_.target.arch_name());
        } else if (name == "target_libc") {
            constant.kind = ConstKind::Str;
            constant.text = builder_.add_text(ctx_.target.libc_name());
        } else if (name == "target_triple") {
            constant.kind = ConstKind::Str;
            constant.text = builder_.add_text(ctx_.target.clang_triple());
        } else if (name == "src_file") {
            constant.kind = ConstKind::Str;
            const base::SourceFile& file = ctx_.sources.file(package_.units[unit_].file);
            constant.text = builder_.add_text(file.path());
        } else if (name == "src_func") {
            constant.kind = ConstKind::Str;
            constant.text = builder_.add_text(text(body_.name));
        } else if (name == "src_line") {
            constant.kind = ConstKind::Int;
            const base::SourceFile& file = ctx_.sources.file(package_.units[unit_].file);
            constant.bits = file.line_column(call_span.start).line;
        } else {
            return std::nullopt;
        }
        return constant;
    }

    return std::nullopt;
}

Operand FunctionLowerer::lower_default_argument(
    const sema::FnSig& sig,
    std::size_t param_index,
    sema::TypeRef target,
    base::Span call_span
) {
    if (!sig.item.valid()) {
        report_unsupported(call_span, "a default argument");
        return unit_operand();
    }

    const front::Ast& owner = package_.ast(sig.unit);
    const auto* fn = std::get_if<front::FnItem>(&owner.items[sig.item].data);
    if (fn == nullptr) {
        report_unsupported(call_span, "a default argument");
        return unit_operand();
    }

    const auto params = owner.params[fn->params];
    if (param_index >= params.size()) {
        report_unsupported(call_span, "a default argument");
        return unit_operand();
    }

    const front::Param& param = params[param_index];
    const std::optional<Constant> constant = default_constant(sig, param, target, call_span);
    if (!constant) {
        report_unsupported(call_span, "a default argument");
        return unit_operand();
    }
    return builder_.constant_operand(*constant);
}

}
