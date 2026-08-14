#include <format>
#include <utility>
#include <variant>

#include "lower/lowerer.hpp"

namespace mosaic::mir {

FunctionLowerer::FunctionLowerer(const LowerContext& context, std::uint32_t unit, Body& body) :
    ctx_(context), package_(context.resolved.package), typed_(context.typed), unit_(unit),
    ast_(package_.ast(unit)), res_(context.resolved.units[unit]), facts_(context.typed.units[unit]),
    body_(body), builder_(body), copy_(context, body.types) {
}

void FunctionLowerer::report(std::string_view code, base::Span span, std::string message) {
    body_.has_errors = true;

    const std::uint64_t key = (static_cast<std::uint64_t>(span.start) << 32U) | span.end;
    for (const std::uint64_t seen : reported_) {
        if (seen == key) {
            return;
        }
    }

    reported_.push_back(key);
    ctx_.diagnostics.error(code, package_.units[unit_].file, span, std::move(message));
}

void FunctionLowerer::report_unsupported(base::Span span, std::string_view what) {
    report(lower_error::unsupported, span, std::format("{} cannot be lowered to MIR yet", what));
}

void FunctionLowerer::begin(front::ItemId item, sema::TypeRef ret, BodyKind kind) {
    range_ = res_.bodies[item.value];
    ret_type_ = ret;
    owner_item_ = item;

    body_.kind = kind;
    body_.item = item;
    body_.unit = unit_;
    body_.locals.reserve(range_.count + 16);

    static_cast<void>(builder_.new_local(LocalDecl{.type = ret, .kind = LocalKind::Return}));

    for (std::uint32_t i = 0; i < range_.count; ++i) {
        const sema::LocalDef& def = res_.locals[range_.start + i];
        const bool is_arg =
            def.kind == sema::LocalKind::Receiver || def.kind == sema::LocalKind::Param;
        body_.arg_count += is_arg ? 1U : 0U;

        static_cast<void>(builder_.new_local(
            LocalDecl{
                .type = facts_.locals[range_.start + i],
                .kind = is_arg ? LocalKind::Arg : LocalKind::Var,
                .name = def.name,
                .is_mut = def.is_mut,
                .has_name = true,
            }
        ));
    }
}

void FunctionLowerer::lower_fn(front::ItemId item, const sema::FnSig& sig) {
    const auto& fn = std::get<front::FnItem>(ast_.items[item].data);

    begin(item, typed_.types.ret(sig.type), BodyKind::Function);
    body_.def = package_.item_def(unit_, item);
    body_.name = fn.name;
    receiver_ = fn.receiver;

    for (std::uint32_t i = 1; i <= body_.arg_count; ++i) {
        if (copy_.needs_release(body_.locals[i].type)) {
            register_drop(LocalId{i}, ast_.items[item].span);
        }
    }

    lower_root(fn.body, true);
    finish();
}

void FunctionLowerer::lower_test(front::ItemId item) {
    const auto& decl = std::get<front::TestItem>(ast_.items[item].data);

    begin(item, primitive(sema::TypeKind::Void), BodyKind::Test);
    body_.def = package_.item_def(unit_, item);
    body_.name = decl.name;

    lower_root(decl.body, true);
    finish();
}

void FunctionLowerer::lower_const(front::ItemId item, sema::DefId def) {
    const auto& decl = std::get<front::ConstItem>(ast_.items[item].data);

    begin(item, typed_.sigs.value(def), BodyKind::Const);
    body_.def = def;
    body_.name = decl.name;

    lower_root(decl.value, false);
    finish();
}

void FunctionLowerer::lower_root(front::ExprId root, bool is_block_body) {
    const auto* block = std::get_if<front::BlockExpr>(&ast_.exprs[root].data);

    if (is_block_body && block != nullptr) {
        lower_body_block(root, *block);
        return;
    }

    lower_into(builder_.place(Body::return_local), ret_type_, root);
    emit_return(ReturnClass::Normal, span_of(root));
}

void FunctionLowerer::lower_body_block(front::ExprId id, const front::BlockExpr& block) {
    const base::Span block_span = span_of(id);
    implicit_exit_ = base::Span{.start = block_span.end - 1, .end = block_span.end};

    for (const front::StmtId stmt : ast_.stmt_lists[block.statements]) {
        lower_stmt(stmt);
    }

    ReturnClass cls = ReturnClass::Normal;
    base::Span span;

    if (block.tail.valid() && live()) {
        span = span_of(block.tail);
        cls = classify_return(block.tail);
        lower_into(builder_.place(Body::return_local), ret_type_, block.tail);
    }

    emit_return(cls, span);
}

void FunctionLowerer::finish() {
    builder_.finish();
}

}
