#include <variant>

#include "lower/lowerer.hpp"
#include "types/adt/variant.hpp"

namespace mosaic::mir {

struct FunctionLowerer::ExprVisitor {
    FunctionLowerer& self;
    const Place& dest;
    sema::TypeRef dest_type;
    front::ExprId id;
    base::Span span;

    void operator()(const front::LiteralExpr&) const {
        self.lower_literal_into(dest, dest_type, id);
    }

    void operator()(const front::NameExpr&) const {
        self.lower_name_into(dest, dest_type, id, self.res_.of(id));
    }

    void operator()(const front::SelfExpr&) const {
        self.lower_name_into(dest, dest_type, id, self.res_.of(id));
    }

    void operator()(const front::UnaryExpr& expr) const {
        self.lower_unary_into(dest, dest_type, id, expr);
    }

    void operator()(const front::BinaryExpr& expr) const {
        self.lower_binary_into(dest, dest_type, id, expr);
    }

    void operator()(const front::CastExpr& expr) const {
        self.lower_cast_into(dest, dest_type, id, expr);
    }

    void operator()(const front::CallExpr& expr) const {
        self.lower_call_into(dest, dest_type, id, expr);
    }

    void operator()(const front::MethodCallExpr& expr) const {
        self.lower_method_call_into(dest, dest_type, id, expr);
    }

    void operator()(const front::FieldExpr& expr) const {
        self.lower_field_into(dest, dest_type, id, expr);
    }

    void operator()(const front::IndexExpr&) const {
        const Place place = self.lower_place(id);
        const sema::TypeRef type = self.type_of(id);
        self.assign(dest, dest_type, Use{.operand = self.operand_of(place, type)}, type, span);
    }

    void operator()(const front::SliceExpr& expr) const {
        self.lower_slice_into(dest, dest_type, id, expr);
    }

    void operator()(const front::StructLiteralExpr& expr) const {
        self.lower_struct_literal_into(dest, dest_type, id, expr);
    }

    void operator()(const front::TryExpr& expr) const {
        self.lower_try_into(dest, dest_type, id, expr);
    }

    void operator()(const front::RangeExpr&) const {
        self.assign_unsupported(dest, dest_type, id, "a range outside a `for` loop");
    }

    void operator()(const front::ArrayExpr& expr) const {
        self.lower_array_into(dest, dest_type, id, expr);
    }

    void operator()(const front::BlockExpr& expr) const {
        self.lower_block_into(dest, dest_type, id, expr);
    }

    void operator()(const front::ClosureExpr&) const {
        self.assign_unsupported(dest, dest_type, id, "a block argument outside a call");
    }

    void operator()(const front::IfExpr& expr) const {
        self.lower_if_into(dest, dest_type, id, expr);
    }

    void operator()(const front::MatchExpr& expr) const {
        self.lower_match_into(dest, dest_type, id, expr);
    }

    void operator()(const front::LoopExpr& expr) const {
        self.lower_loop_into(dest, dest_type, expr, span);
    }

    void operator()(const front::WhileExpr& expr) const {
        self.lower_while(expr, span);
        self.assign_unit(dest, dest_type, span);
    }

    void operator()(const front::ForExpr& expr) const {
        self.lower_for(id, expr, span);
        self.assign_unit(dest, dest_type, span);
    }

    void operator()(const front::ReturnExpr& expr) const {
        self.lower_return(expr.value, span);
    }

    void operator()(const front::BreakExpr& expr) const {
        self.lower_break(expr, span);
    }

    void operator()(const front::ContinueExpr& expr) const {
        self.lower_continue(expr, span);
    }

    void operator()(const front::ErrorExpr&) const {
        self.assign_unsupported(dest, dest_type, id, "an erroneous expression");
    }
};

void FunctionLowerer::lower_into(const Place& dest, sema::TypeRef dest_type, front::ExprId id) {
    if (!live() || !id.valid()) {
        return;
    }

    const DepthGuard guard(*this);
    if (!guard.ok()) {
        report(lower_error::depth, span_of(id), "expression nesting is too deep to lower");
        return;
    }

    const front::Expr& expr = ast_.exprs[id];
    std::visit(
        ExprVisitor{
            .self = *this,
            .dest = dest,
            .dest_type = dest_type,
            .id = id,
            .span = expr.span,
        },
        expr.data
    );
}

void FunctionLowerer::lower_discard(front::ExprId id) {
    if (!live() || !id.valid()) {
        return;
    }

    const sema::TypeRef type = type_of(id);
    lower_into(builder_.place(new_temp(type)), type, id);
}

void FunctionLowerer::lower_literal_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id
) {
    Constant constant;
    static_cast<void>(folded_literal(id, constant));
    const Operand operand = builder_.constant_operand(constant);
    assign(dest, dest_type, Use{.operand = operand}, type_of(id), span_of(id));
}

void FunctionLowerer::lower_name_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    const sema::Resolution& resolution
) {
    const bool is_local = resolution.kind == sema::ResKind::Local;
    if (is_local || resolution.kind == sema::ResKind::Field) {
        const Place place = lower_place(id);
        const sema::TypeRef type = type_of(id);
        assign(dest, dest_type, Use{.operand = operand_of(place, type)}, type, span_of(id));
        return;
    }

    if (resolution.kind == sema::ResKind::GenericParam) {
        const auto& params = ast_.generic_params;
        if (resolution.id < params.size() && params.storage()[resolution.id].is_const) {
            const sema::TypeRef type = body_.types.const_param(unit_, resolution.id);
            assign(dest, dest_type, ConstGeneric{.type = type}, type_of(id), span_of(id));
            return;
        }
    }

    if (resolution.kind == sema::ResKind::Item || resolution.kind == sema::ResKind::Builtin) {
        front::List<front::TypeId> generics;
        if (const auto* name = std::get_if<front::NameExpr>(&ast_.exprs[id].data)) {
            generics = name->generics;
        }
        lower_item_value_into(dest, dest_type, id, resolution, generics);
        return;
    }

    assign_unsupported(dest, dest_type, id, "this name");
}

void FunctionLowerer::lower_item_value_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    const sema::Resolution& resolution,
    front::List<front::TypeId> generics
) {
    const sema::DefId def{resolution.id};
    const sema::TypeRef type = type_of(id);
    const sema::VariantRef variant = sema::variant_of(package_, typed_.adts, def);

    if (variant.valid()) {
        if (kind(type) != sema::TypeKind::Adt) {
            assign_unsupported(dest, dest_type, id, "a variant constructor used as a value");
            return;
        }
        lower_variant_into(dest, dest_type, id, variant, {});
        return;
    }

    const sema::DefKind def_kind = package_.defs[def].kind;
    const bool callable = def_kind == sema::DefKind::Fn || def_kind == sema::DefKind::Method;
    if (!callable && def_kind != sema::DefKind::Const) {
        assign_unsupported(dest, dest_type, id, "this item used as a value");
        return;
    }

    Constant constant{.kind = ConstKind::Item, .type = type, .def = def};
    const sema::FnSig* sig = typed_.sigs.fn(def);
    if (sig != nullptr && kind(type) == sema::TypeKind::Fn) {
        constant.type_args = explicit_type_args(*sig, generics);
        if (constant.type_args.empty()) {
            const auto params = body_.types.args(type);
            constant.type_args =
                infer_type_args(*sig, params, body_.types.ret(type), type, sema::TypeRef{});
        }
    }

    const Operand operand = builder_.constant_operand(constant);
    assign(dest, dest_type, Use{.operand = operand}, type, span_of(id));
}

void FunctionLowerer::lower_block_into(
    const Place& dest,
    sema::TypeRef dest_type,
    front::ExprId id,
    const front::BlockExpr& block
) {
    const std::size_t mark = cleanup_.size();

    for (const front::StmtId stmt : ast_.stmt_lists[block.statements]) {
        lower_stmt(stmt);
    }

    if (block.tail.valid()) {
        lower_into(dest, dest_type, block.tail);
    } else if (live()) {
        assign_unit(dest, dest_type, span_of(id));
    }

    const base::Span block_span = span_of(id);
    pop_scope(mark, base::Span{.start = block_span.end - 1, .end = block_span.end});
}

void FunctionLowerer::lower_stmt(front::StmtId id) {
    if (!live()) {
        return;
    }

    const front::Stmt& stmt = ast_.stmts[id];
    statement_span_ = stmt.span;

    if (const auto* let = std::get_if<front::LetStmt>(&stmt.data)) {
        lower_let(*let, stmt.span);
    } else if (const auto* defer = std::get_if<front::DeferStmt>(&stmt.data)) {
        register_defer(*defer, stmt.span);
    } else if (const auto* expr = std::get_if<front::ExprStmt>(&stmt.data)) {
        const std::size_t mark = cleanup_.size();
        lower_discard(expr->expr);
        pop_scope(mark);
    }
}

void FunctionLowerer::register_uninitialized_local(const front::LetStmt& let, base::Span span) {
    const auto* binding = std::get_if<front::BindingPattern>(&ast_.patterns[let.pattern].data);
    const sema::Resolution& resolution = res_.patterns[let.pattern.value];
    if (binding == nullptr || resolution.kind != sema::ResKind::Local) {
        return;
    }

    register_local(local_of(resolution.id), span, true);
}

void FunctionLowerer::lower_let(const front::LetStmt& let, base::Span span) {
    if (!let.pattern.valid()) {
        return;
    }

    if (!let.init.valid()) {
        register_uninitialized_local(let, span);
        return;
    }

    const std::size_t temporaries = cleanup_.size();
    const front::Pattern& pattern = ast_.patterns[let.pattern];
    const auto* binding = std::get_if<front::BindingPattern>(&pattern.data);
    const sema::Resolution& resolution = res_.patterns[let.pattern.value];

    if (binding != nullptr && binding->mode == front::BindingMode::Value &&
        resolution.kind == sema::ResKind::Local) {
        const LocalId local = local_of(resolution.id);
        const sema::TypeRef type = body_.locals[local.value].type;
        const auto* unary = std::get_if<front::UnaryExpr>(&ast_.exprs[let.init].data);
        const bool borrowed_temporary = unary != nullptr &&
            (unary->op == front::UnaryOp::AddrOf || unary->op == front::UnaryOp::AddrOfMut) &&
            !is_place_expr(unary->operand);

        if (borrowed_temporary) {
            const sema::TypeRef operand_type = type_of(unary->operand);
            const LocalId temp = new_temp(operand_type);
            const std::size_t inner_mark = cleanup_.size();
            lower_into(builder_.place(temp), operand_type, unary->operand);
            pop_scope(inner_mark);

            const BorrowKind kind =
                unary->op == front::UnaryOp::AddrOf ? BorrowKind::Shared : BorrowKind::Mut;
            assign(
                builder_.place(local),
                type,
                Borrow{.kind = kind, .place = builder_.place(temp)},
                type_of(let.init),
                span_of(let.init)
            );
            register_local(local, span, true);
            return;
        }

        lower_into(builder_.place(local), type, let.init);
        pop_scope(temporaries);

        register_local(local, span, true);
        return;
    }

    sema::TypeRef type;
    const Place place = lower_scrutinee(let.init, type);
    test_pattern(let.pattern, place, type, builder_.trap_block(TrapKind::Unreachable));
    bind_pattern(let.pattern, place, type);
    settle_pattern(let.pattern, place, type);
    pop_scope(temporaries);
    register_pattern_locals(let.pattern, 0);
}

}
