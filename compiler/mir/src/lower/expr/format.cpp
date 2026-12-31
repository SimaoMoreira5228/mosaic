#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "lower/lowerer.hpp"
#include "types/lower/subst.hpp"

namespace mosaic::mir {

namespace {

struct FormatPiece {
    bool value = false;
    std::string text;
};

std::vector<FormatPiece> split_format(std::string_view text) {
    std::vector<FormatPiece> pieces;
    std::string literal;
    std::size_t index = 0;

    while (index < text.size()) {
        const char byte = text[index];
        if (byte == '{') {
            if (index + 1 < text.size() && text[index + 1] == '{') {
                literal.push_back('{');
                index += 2;
                continue;
            }
            if (!literal.empty()) {
                pieces.push_back(FormatPiece{.value = false, .text = std::move(literal)});
                literal.clear();
            }
            pieces.push_back(FormatPiece{.value = true, .text = {}});
            index += 2;
            continue;
        }
        if (byte == '}') {
            literal.push_back('}');
            index += 2;
            continue;
        }
        literal.push_back(byte);
        index += 1;
    }

    if (!literal.empty()) {
        pieces.push_back(FormatPiece{.value = false, .text = std::move(literal)});
    }
    return pieces;
}

}

sema::DefId
FunctionLowerer::find_std_helper(std::string_view module_path, std::string_view name) const {
    for (std::uint32_t index = 0; index < package_.defs.size(); ++index) {
        const sema::DefId candidate{index};
        const sema::Def& data = package_.defs[candidate];
        if (data.unit >= package_.unit_modules.size()) {
            continue;
        }
        const sema::ModuleId module = package_.unit_modules[data.unit];
        if (module.value >= package_.modules.size()) {
            continue;
        }
        if (text(package_.modules[module].path) != module_path || text(data.name) != name) {
            continue;
        }
        return candidate;
    }
    return {};
}

void FunctionLowerer::emit_synthetic_call(
    const Place& dest,
    sema::TypeRef dest_type,
    sema::DefId def,
    std::span<const Operand> args,
    base::Span span
) {
    const sema::FnSig* sig = typed_.sigs.fn(def);
    if (sig == nullptr) {
        assign_unsupported(dest, dest_type, {}, "this call");
        return;
    }

    std::vector<sema::TypeRef> actual;
    actual.reserve(args.size());
    for (const Operand& operand : args) {
        actual.push_back(operand_type(operand));
    }

    const List<TypeArg> type_args =
        infer_type_args(*sig, actual, sema::TypeRef{}, sema::TypeRef{}, sema::TypeRef{});

    sema::Substitution subst(body_.types);
    for (const TypeArg& arg : body_.type_args[type_args]) {
        const sema::TypeNode node = body_.types.node(arg.param);
        subst.add(node.b, node.a, std::span<const sema::TypeRef>(&arg.type, 1));
    }
    const sema::TypeRef ret = subst.apply(typed_.types.ret(sig->type));

    PreparedCall call;
    call.callee = Callee{
        .kind = CalleeKind::Direct,
        .def = def,
        .type_args = type_args,
        .value = {},
        .self_type = {},
    };
    call.args = builder_.add_operands(args);
    call.ret = ret;
    emit_call(call, dest, dest_type, span, false);
}

Operand FunctionLowerer::borrow_value(
    const Place& place,
    sema::TypeRef value_type,
    bool is_mut,
    base::Span span
) {
    const sema::TypeRef ref_type = body_.types.ref(value_type, is_mut);
    const LocalId temp = new_temp(ref_type);
    builder_.emit(
        span,
        Assign{
            .dest = builder_.place(temp),
            .value = Borrow{
                .kind = is_mut ? BorrowKind::Mut : BorrowKind::Shared,
                .place = place,
            },
        }
    );
    return operand_of(builder_.place(temp), ref_type);
}

void FunctionLowerer::emit_format_intrinsic(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    std::span<const front::ExprId> args,
    std::string_view name,
    base::Span span
) {
    if (args.size() < 2) {
        assign_unsupported(dest, dest_type, id, "this format call");
        return;
    }

    const bool writing = name == "write_fmt";
    const sema::DefId state_def =
        find_std_helper("std.fmt", writing ? "FormatState" : "FormatString");
    const sema::DefId new_def =
        find_std_helper("std.fmt", writing ? "format_state_new" : "format_string_new");
    const sema::DefId text_def =
        find_std_helper("std.fmt", writing ? "format_state_text" : "format_string_text");
    const sema::DefId value_def =
        find_std_helper("std.fmt", writing ? "format_state_value" : "format_string_value");
    const sema::DefId finish_def =
        find_std_helper("std.fmt", writing ? "format_state_finish" : "format_string_finish");
    if (!state_def.valid() || !new_def.valid() || !text_def.valid() || !value_def.valid() ||
        !finish_def.valid()) {
        assign_unsupported(dest, dest_type, id, "this format call");
        return;
    }

    const sema::TypeRef parameter_type = type_of(args[0]);
    sema::TypeRef state_arg = parameter_type;
    if (writing) {
        if (kind(parameter_type) != sema::TypeKind::RefMut) {
            assign_unsupported(dest, dest_type, id, "this format call");
            return;
        }
        state_arg = body_.types.inner(parameter_type);
    }
    const sema::TypeRef state_type =
        body_.types.adt(state_def, std::span<const sema::TypeRef>(&state_arg, 1));

    const LocalId state_local = new_temp(state_type);
    const Place state_place = builder_.place(state_local);
    const Operand init = lower_argument(args[0]);
    emit_synthetic_call(state_place, state_type, new_def, std::span<const Operand>(&init, 1), span);

    const auto* literal = std::get_if<front::LiteralExpr>(&ast_.exprs[args[1]].data);
    if (literal == nullptr) {
        assign_unsupported(dest, dest_type, id, "this format call");
        return;
    }
    const std::string_view template_text = ast_.strings[literal->literal.bytes()];
    const std::vector<FormatPiece> pieces = split_format(template_text);

    std::size_t value_index = 2;
    for (const FormatPiece& piece : pieces) {
        const Operand state_ref = borrow_value(state_place, state_type, true, span);
        std::vector<Operand> call_args;
        call_args.push_back(state_ref);
        if (piece.value) {
            const front::ExprId expr = args[value_index++];
            const sema::TypeRef value_type = type_of(expr);
            Place value_place;
            if (is_place_expr(expr)) {
                value_place = lower_place(expr);
            } else {
                const LocalId temp = new_temp(value_type);
                value_place = builder_.place(temp);
                lower_into(value_place, value_type, expr);
            }
            call_args.push_back(borrow_value(value_place, value_type, false, span));
            const LocalId done = new_temp(primitive(sema::TypeKind::Void));
            emit_synthetic_call(
                builder_.place(done),
                primitive(sema::TypeKind::Void),
                value_def,
                call_args,
                span
            );
            continue;
        }

        call_args.push_back(builder_.constant_operand(
            Constant{
                .kind = ConstKind::Str,
                .type = primitive(sema::TypeKind::StringView),
                .text = builder_.add_text(piece.text),
            }
        ));
        const LocalId done = new_temp(primitive(sema::TypeKind::Void));
        emit_synthetic_call(
            builder_.place(done),
            primitive(sema::TypeKind::Void),
            text_def,
            call_args,
            span
        );
    }

    const Operand finish = operand_of(state_place, state_type);
    emit_synthetic_call(dest, dest_type, finish_def, std::span<const Operand>(&finish, 1), span);
}

}
