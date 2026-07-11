#include "types/lower/const_eval.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <variant>
#include <vector>

namespace mosaic::sema {

namespace {

std::optional<std::uint64_t> apply(front::BinaryOp op, std::uint64_t lhs, std::uint64_t rhs) {
    switch (op) {
    case front::BinaryOp::Add:
        return lhs + rhs;
    case front::BinaryOp::Sub:
        if (rhs > lhs) {
            return std::nullopt;
        }
        return lhs - rhs;
    case front::BinaryOp::Mul:
        return lhs * rhs;
    case front::BinaryOp::Div:
        if (rhs == 0) {
            return std::nullopt;
        }
        return lhs / rhs;
    case front::BinaryOp::Rem:
        if (rhs == 0) {
            return std::nullopt;
        }
        return lhs % rhs;
    case front::BinaryOp::Shl:
        if (rhs >= 64) {
            return std::nullopt;
        }
        return lhs << rhs;
    case front::BinaryOp::Shr:
        if (rhs >= 64) {
            return std::nullopt;
        }
        return lhs >> rhs;
    default:
        return std::nullopt;
    }
}

bool is_integer_name(std::string_view name) {
    return name == "i8" || name == "i16" || name == "i32" || name == "i64" || name == "isize" ||
        name == "u8" || name == "u16" || name == "u32" || name == "u64" || name == "usize";
}

enum class FlowKind : std::uint8_t {
    Fail,
    Value,
    Return,
};

struct Flow {
    FlowKind kind = FlowKind::Fail;
    std::uint64_t number = 0;

    [[nodiscard]] static Flow fail() {
        return {};
    }

    [[nodiscard]] static Flow value(std::uint64_t number) {
        return Flow{.kind = FlowKind::Value, .number = number};
    }

    [[nodiscard]] static Flow returned(std::uint64_t number) {
        return Flow{.kind = FlowKind::Return, .number = number};
    }
};

struct Binding {
    std::uint32_t unit = 0;
    std::uint32_t item = 0;
    std::uint32_t local = 0;
    std::uint64_t number = 0;
};

struct BindingsGuard {
    std::vector<Binding>& bindings;
    std::size_t mark = 0;

    explicit BindingsGuard(std::vector<Binding>& list) : bindings(list), mark(list.size()) {
    }

    BindingsGuard(const BindingsGuard&) = delete;
    BindingsGuard& operator=(const BindingsGuard&) = delete;

    ~BindingsGuard() {
        bindings.resize(mark);
    }
};

struct ActiveGuard {
    std::vector<DefId>& active;
    bool entered = false;

    ActiveGuard(std::vector<DefId>& list, DefId def) : active(list) {
        if (std::find(active.begin(), active.end(), def) == active.end()) {
            active.push_back(def);
            entered = true;
        }
    }

    ActiveGuard(const ActiveGuard&) = delete;
    ActiveGuard& operator=(const ActiveGuard&) = delete;

    ~ActiveGuard() {
        if (entered) {
            active.pop_back();
        }
    }
};

class Evaluator {
  public:
    Evaluator(const Resolved& resolved, const base::Interner& interner) :
        resolved_(resolved), interner_(interner) {
    }

    [[nodiscard]] std::optional<std::uint64_t> eval(std::uint32_t unit, front::ExprId expr) {
        const Flow flow = run(unit, expr, 0, front::ItemId::none);
        if (flow.kind == FlowKind::Fail) {
            return std::nullopt;
        }
        return flow.number;
    }

  private:
    [[nodiscard]] Flow
    run(std::uint32_t unit, front::ExprId expr, std::size_t depth, std::uint32_t frame) {
        if (!expr.valid() || depth >= max_const_depth) {
            return Flow::fail();
        }

        const front::Ast& ast = resolved_.package.ast(unit);
        const front::ExprData& data = ast.exprs[expr].data;

        if (const auto* literal = std::get_if<front::LiteralExpr>(&data)) {
            if (literal->literal.kind != front::LiteralKind::Integer) {
                return Flow::fail();
            }
            return Flow::value(literal->literal.integer());
        }

        if (const auto* binary = std::get_if<front::BinaryExpr>(&data)) {
            const Flow lhs = run(unit, binary->lhs, depth + 1, frame);
            if (lhs.kind != FlowKind::Value) {
                return lhs;
            }
            const Flow rhs = run(unit, binary->rhs, depth + 1, frame);
            if (rhs.kind != FlowKind::Value) {
                return rhs;
            }
            const auto result = apply(binary->op, lhs.number, rhs.number);
            return result ? Flow::value(*result) : Flow::fail();
        }

        if (const auto* cast = std::get_if<front::CastExpr>(&data)) {
            return run(unit, cast->operand, depth + 1, frame);
        }

        if (const auto* call = std::get_if<front::CallExpr>(&data)) {
            return run_call(unit, *call, depth, frame);
        }

        if (const auto* call = std::get_if<front::MethodCallExpr>(&data)) {
            return run_method_call(unit, expr, *call, depth, frame);
        }

        if (const auto* block = std::get_if<front::BlockExpr>(&data)) {
            return run_block(unit, *block, depth + 1, frame);
        }

        if (const auto* ret = std::get_if<front::ReturnExpr>(&data)) {
            if (!ret->value.valid()) {
                return Flow::fail();
            }
            const Flow value = run(unit, ret->value, depth + 1, frame);
            if (value.kind != FlowKind::Value) {
                return value;
            }
            return Flow::returned(value.number);
        }

        if (std::holds_alternative<front::NameExpr>(data)) {
            return run_name(unit, expr, depth, frame);
        }

        return Flow::fail();
    }

    [[nodiscard]] Flow
    run_name(std::uint32_t unit, front::ExprId expr, std::size_t depth, std::uint32_t frame) {
        const Resolution& resolution = resolved_.units[unit].of(expr);

        if (resolution.kind == ResKind::Local) {
            for (auto it = bindings_.rbegin(); it != bindings_.rend(); ++it) {
                if (it->unit == unit && it->item == frame && it->local == resolution.id) {
                    return Flow::value(it->number);
                }
            }
            return Flow::fail();
        }

        if (resolution.kind != ResKind::Item) {
            return Flow::fail();
        }

        const DefId def{resolution.id};
        const Def& data = resolved_.package.defs[def];
        if (data.kind != DefKind::Const) {
            return Flow::fail();
        }

        ActiveGuard guard(active_, def);
        if (!guard.entered) {
            return Flow::fail();
        }

        const front::Ast& owner = resolved_.package.ast(data.unit);
        const auto& item = std::get<front::ConstItem>(owner.items[data.item].data);
        return run(data.unit, item.value, depth + 1, data.item.value);
    }

    [[nodiscard]] Flow run_call(
        std::uint32_t unit,
        const front::CallExpr& call,
        std::size_t depth,
        std::uint32_t frame
    ) {
        if (call.block.valid()) {
            return Flow::fail();
        }

        const Resolution& callee = resolved_.units[unit].of(call.callee);
        if (callee.kind != ResKind::Item) {
            return Flow::fail();
        }

        const DefId def{callee.id};
        const front::Ast& caller = resolved_.package.ast(unit);
        return run_function(def, unit, caller.expr_lists[call.args], depth, frame);
    }

    [[nodiscard]] Flow run_method_call(
        std::uint32_t unit,
        front::ExprId expr,
        const front::MethodCallExpr& call,
        std::size_t depth,
        std::uint32_t frame
    ) {
        if (call.block.valid()) {
            return Flow::fail();
        }

        const Resolution& callee = resolved_.units[unit].of(expr);
        if (callee.kind != ResKind::Item) {
            return Flow::fail();
        }

        const DefId def{callee.id};
        const Def& data = resolved_.package.defs[def];
        if (data.kind != DefKind::Fn && data.kind != DefKind::Method) {
            return Flow::fail();
        }

        const front::Ast& owner = resolved_.package.ast(data.unit);
        const auto* fn = std::get_if<front::FnItem>(&owner.items[data.item].data);
        if (fn == nullptr || (data.kind == DefKind::Method && !fn->is_static)) {
            return Flow::fail();
        }

        const front::Ast& caller = resolved_.package.ast(unit);
        return run_function(def, unit, caller.expr_lists[call.args], depth, frame);
    }

    [[nodiscard]] Flow run_function(
        DefId def,
        std::uint32_t caller_unit,
        std::span<const front::ExprId> args,
        std::size_t depth,
        std::uint32_t caller_frame
    ) {
        const Def& data = resolved_.package.defs[def];
        if (data.kind != DefKind::Fn && data.kind != DefKind::Method) {
            return Flow::fail();
        }

        const front::Ast& owner = resolved_.package.ast(data.unit);
        const auto* fn = std::get_if<front::FnItem>(&owner.items[data.item].data);
        if (fn == nullptr || !fn->is_const || fn->receiver != front::Receiver::None ||
            !fn->generics.empty() || fn->is_unsafe || !fn->body.valid()) {
            return Flow::fail();
        }
        if (data.kind == DefKind::Method && !fn->is_static) {
            return Flow::fail();
        }

        const auto params = owner.params[fn->params];
        if (args.size() != params.size()) {
            return Flow::fail();
        }

        for (const front::Param& param : params) {
            if (!is_integer_type(data.unit, param.type)) {
                return Flow::fail();
            }
        }
        if (!fn->ret.valid() || !is_integer_type(data.unit, fn->ret)) {
            return Flow::fail();
        }

        std::vector<std::uint64_t> values;
        values.reserve(args.size());
        for (const front::ExprId arg : args) {
            const Flow value = run(caller_unit, arg, depth + 1, caller_frame);
            if (value.kind != FlowKind::Value) {
                return value;
            }
            values.push_back(value.number);
        }

        ActiveGuard call_guard(active_, def);
        if (!call_guard.entered) {
            return Flow::fail();
        }

        const UnitResolution& callee_unit = resolved_.units[data.unit];
        const LocalRange range = callee_unit.bodies[data.item.value];
        if (range.count < params.size()) {
            return Flow::fail();
        }

        BindingsGuard bindings_guard(bindings_);
        for (std::uint32_t i = 0; i < params.size(); ++i) {
            const LocalDef& local = callee_unit.locals[range.start + i];
            if (local.kind != LocalKind::Param) {
                return Flow::fail();
            }
            bindings_.push_back(
                Binding{
                    .unit = data.unit,
                    .item = data.item.value,
                    .local = i,
                    .number = values[i],
                }
            );
        }

        const Flow body = run(data.unit, fn->body, depth + 1, data.item.value);
        if (body.kind == FlowKind::Fail) {
            return body;
        }
        return Flow::value(body.number);
    }

    [[nodiscard]] Flow run_block(
        std::uint32_t unit,
        const front::BlockExpr& block,
        std::size_t depth,
        std::uint32_t frame
    ) {
        BindingsGuard guard(bindings_);
        const front::Ast& ast = resolved_.package.ast(unit);

        for (const front::StmtId id : ast.stmt_lists[block.statements]) {
            const front::Stmt& stmt = ast.stmts[id];

            if (const auto* let = std::get_if<front::LetStmt>(&stmt.data)) {
                if (!let->init.valid()) {
                    return Flow::fail();
                }
                const Flow init = run(unit, let->init, depth + 1, frame);
                if (init.kind != FlowKind::Value) {
                    return init;
                }
                if (!bind_pattern(unit, let->pattern, init.number, frame)) {
                    return Flow::fail();
                }
                continue;
            }

            if (const auto* expr = std::get_if<front::ExprStmt>(&stmt.data)) {
                const Flow flow = run(unit, expr->expr, depth + 1, frame);
                if (flow.kind == FlowKind::Fail || flow.kind == FlowKind::Return) {
                    return flow;
                }
                continue;
            }

            return Flow::fail();
        }

        if (!block.tail.valid()) {
            return Flow::fail();
        }
        return run(unit, block.tail, depth + 1, frame);
    }

    [[nodiscard]] bool bind_pattern(
        std::uint32_t unit,
        front::PatternId pattern,
        std::uint64_t number,
        std::uint32_t frame
    ) {
        if (!pattern.valid()) {
            return false;
        }

        const front::Pattern& data = resolved_.package.ast(unit).patterns[pattern];
        if (std::holds_alternative<front::WildcardPattern>(data.data)) {
            return true;
        }
        if (!std::holds_alternative<front::BindingPattern>(data.data)) {
            return false;
        }

        const Resolution& resolution = resolved_.units[unit].of(pattern);
        if (resolution.kind != ResKind::Local) {
            return false;
        }

        bindings_.push_back(
            Binding{
                .unit = unit,
                .item = frame,
                .local = resolution.id,
                .number = number,
            }
        );
        return true;
    }

    [[nodiscard]] bool is_integer_type(std::uint32_t unit, front::TypeId id) const {
        if (!id.valid()) {
            return false;
        }

        const Resolution& resolution = resolved_.units[unit].of(id);
        if (resolution.kind != ResKind::Builtin && resolution.kind != ResKind::Item) {
            return false;
        }

        const Def& def = resolved_.package.defs[DefId{resolution.id}];
        if (def.kind != DefKind::Builtin) {
            return false;
        }
        return is_integer_name(interner_.resolve(def.name));
    }

    const Resolved& resolved_;
    const base::Interner& interner_;
    std::vector<Binding> bindings_;
    std::vector<DefId> active_;
};

}

std::optional<std::uint64_t> ConstEval::eval(std::uint32_t unit, front::ExprId expr) const {
    return Evaluator(resolved_, interner_).eval(unit, expr);
}

}
