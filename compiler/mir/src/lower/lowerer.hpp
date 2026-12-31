#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "ast/ast.hpp"
#include "def/def.hpp"
#include "interner.hpp"
#include "ir/body.hpp"
#include "lower/context.hpp"
#include "lower/expr/copy.hpp"
#include "lower/function/builder.hpp"
#include "package/resolve.hpp"
#include "resolve/resolution.hpp"
#include "span.hpp"
#include "types/adt/adt.hpp"
#include "types/core/sig.hpp"
#include "types/core/typed.hpp"

namespace mosaic::mir {

inline constexpr std::size_t max_lower_depth = 2048;

enum class ExitKind : std::uint8_t {
    Normal,
    Error,
};

enum class ItemMode : std::uint8_t {
    Value,
    Shared,
    Mut,
};

enum class Leaves : std::uint8_t {
    Scope,
    Function,
};

enum class ReturnClass : std::uint8_t {
    Normal,
    Error,
    Dynamic,
};

struct OwnerGenerics {
    std::uint32_t unit = 0;
    std::uint32_t start = 0;
    std::uint32_t count = 0;
};

struct PreparedCall {
    Callee callee;
    List<Operand> args;
    sema::TypeRef ret;
};

struct CleanupEntry {
    ObligationId id;
    ObligationKind kind = ObligationKind::Defer;
    front::ExprId body;
    LocalId local;
    bool has_call = false;
    bool storage_only = false;
    PreparedCall call;
    base::Span span;
};

struct LoopFrame {
    std::optional<base::Symbol> label;
    BlockId break_block;
    BlockId continue_block;
    std::size_t cleanup_mark = 0;
    bool has_dest = false;
    Place dest = {};
    sema::TypeRef dest_type = {};
};

struct OrChoice {
    front::PatternId pattern;
    LocalId local;
};

struct PendingClosure {
    std::uint32_t id = 0;
    front::ItemId item;
    base::Symbol name;
};

struct CtorTarget {
    sema::VariantRef variant;
    bool is_ctor = false;
};

class FunctionLowerer {
  public:
    FunctionLowerer(const LowerContext& context, std::uint32_t unit, Body& body);

    void lower_fn(front::ItemId item, const sema::FnSig& sig);
    void lower_test(front::ItemId item);
    void lower_const(front::ItemId item, sema::DefId def);
    void lower_closure(const PendingClosure& pending);
    [[nodiscard]] std::vector<PendingClosure> take_pending();

  private:
    static constexpr std::uint32_t env_local = 1;
    static constexpr std::uint32_t env_arity = 2;

    struct ExprVisitor;
    class DepthGuard;

    [[nodiscard]] const front::Ast& ast() const {
        return ast_;
    }

    [[nodiscard]] bool live() const {
        return builder_.live();
    }

    [[nodiscard]] sema::TypeRef type_of(front::ExprId id) const {
        return facts_.of(id);
    }

    [[nodiscard]] sema::TypeKind kind(sema::TypeRef type) const {
        return body_.types.kind(type);
    }

    [[nodiscard]] base::Span span_of(front::ExprId id) const {
        return ast_.exprs[id].span;
    }

    [[nodiscard]] std::string_view text(base::Symbol symbol) const {
        return ctx_.interner.resolve(symbol);
    }

    [[nodiscard]] static sema::TypeRef primitive(sema::TypeKind kind) {
        return sema::TypeTable::primitive(kind);
    }

    void report(std::string_view code, base::Span span, std::string message);
    void report_unsupported(base::Span span, std::string_view what);
    void begin(front::ItemId item, sema::TypeRef ret, BodyKind kind);
    void lower_root(front::ExprId root, bool is_block_body);
    void finish();
    void lower_body_block(front::ExprId id, const front::BlockExpr& block);

    [[nodiscard]] LocalId new_temp(sema::TypeRef type);
    [[nodiscard]] Operand operand_of(const Place& place, sema::TypeRef type);
    [[nodiscard]] Operand move_of(const Place& place) const;
    [[nodiscard]] Operand binding_of(const Place& place, sema::TypeRef type);
    [[nodiscard]] Operand unit_operand();
    [[nodiscard]] Operand bool_operand(bool value);
    [[nodiscard]] Operand int_operand(std::uint64_t value, sema::TypeRef type);
    [[nodiscard]] Operand lower_operand(front::ExprId id);
    [[nodiscard]] Operand lower_operand_as(front::ExprId id, sema::TypeRef target);
    [[nodiscard]] Operand lower_argument(front::ExprId arg);
    [[nodiscard]] Operand lower_argument_as(front::ExprId arg, sema::TypeRef target);
    [[nodiscard]] Operand lower_default_argument(
        const sema::FnSig& sig,
        std::size_t param_index,
        sema::TypeRef target,
        base::Span call_span
    );
    [[nodiscard]] std::optional<Constant> default_constant(
        const sema::FnSig& sig,
        const front::Param& param,
        sema::TypeRef target,
        base::Span call_span
    );
    [[nodiscard]] Operand
    coerce_operand(const Operand& operand, sema::TypeRef from, sema::TypeRef to, base::Span span);
    [[nodiscard]] bool needs_coercion(sema::TypeRef from, sema::TypeRef to) const;
    [[nodiscard]] sema::TypeRef place_type(const Place& place) const;
    [[nodiscard]] sema::TypeRef operand_type(const Operand& operand) const;
    [[nodiscard]] Constant
    literal_constant(const front::Literal& literal, sema::TypeRef type, bool negated);
    [[nodiscard]] bool folded_literal(front::ExprId id, Constant& out);
    void assign(
        const Place& dest,
        sema::TypeRef dest_type,
        Rvalue value,
        sema::TypeRef value_type,
        base::Span span
    );
    void assign_unit(const Place& dest, sema::TypeRef dest_type, base::Span span);
    void assign_unsupported(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        std::string_view what
    );

    void lower_into(const Place& dest, sema::TypeRef dest_type, front::ExprId id);
    void lower_discard(front::ExprId id);
    void lower_literal_into(const Place& dest, sema::TypeRef dest_type, front::ExprId id);
    void lower_name_into(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        const sema::Resolution& resolution
    );
    void lower_item_value_into(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        const sema::Resolution& resolution,
        front::List<front::TypeId> generics
    );
    void lower_block_into(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        const front::BlockExpr& block
    );
    [[nodiscard]] bool block_lowerable(front::ExprId block) const;
    [[nodiscard]] LocalId local_of(std::uint32_t id) const {
        if (closure_ == nullptr) {
            return LocalId{id + 1};
        }
        return LocalId{id - closure_->first_local + env_arity};
    }

    [[nodiscard]] LocalId root_of_local(std::uint32_t id) {
        if (closure_ == nullptr || id >= closure_->first_local) {
            return local_of(id);
        }
        return captured_root(id);
    }

    [[nodiscard]] LocalId captured_root(std::uint32_t id);
    [[nodiscard]] Operand lower_block_operand(front::ExprId block);
    void lower_stmt(front::StmtId id);
    void lower_let(const front::LetStmt& let, base::Span span);

    [[nodiscard]] bool is_place_expr(front::ExprId id) const;
    [[nodiscard]] bool is_length_field(front::ExprId id) const;
    [[nodiscard]] Place lower_place(front::ExprId id);
    [[nodiscard]] LocalId build_place(front::ExprId id, std::size_t mark);
    [[nodiscard]] LocalId base_root(front::ExprId id, std::size_t mark);
    [[nodiscard]] LocalId materialize(front::ExprId id);
    [[nodiscard]] LocalId build_self_field(const sema::Resolution& resolution, std::size_t mark);
    [[nodiscard]] LocalId build_field(front::ExprId id, std::size_t mark);
    [[nodiscard]] LocalId build_index(front::ExprId id, std::size_t mark);
    [[nodiscard]] LocalId build_deref(front::ExprId id, std::size_t mark);
    [[nodiscard]] sema::TypeRef peel_references(LocalId root, std::size_t mark);
    [[nodiscard]] sema::TypeRef current_type(LocalId root, std::size_t mark) const;
    [[nodiscard]] Place snapshot_place(LocalId root, std::size_t mark);
    [[nodiscard]] Place finish_place(LocalId root, std::size_t mark);
    [[nodiscard]] Place lower_scrutinee(front::ExprId id, sema::TypeRef& type);
    [[nodiscard]] Place peeled(const Place& place, sema::TypeRef& type);
    [[nodiscard]] LocalId index_local(front::ExprId index);
    [[nodiscard]] std::optional<std::uint64_t> constant_index(front::ExprId index) const;
    void emit_bounds_check(const Place& base, LocalId index, base::Span span);
    void lower_slice_into(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        const front::SliceExpr& expr
    );
    void lower_field_into(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        const front::FieldExpr& expr
    );

    void lower_binary_into(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        const front::BinaryExpr& expr
    );
    void lower_unary_into(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        const front::UnaryExpr& expr
    );
    void lower_cast_into(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        const front::CastExpr& expr
    );
    void lower_assign(front::ExprId id, const front::BinaryExpr& expr, base::Span span);
    void lower_operator_into(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        const front::BinaryExpr& expr,
        sema::DefId method
    );
    void emit_operator(
        sema::DefId method,
        const sema::FnSig& sig,
        const Operand& receiver,
        const Operand& argument,
        sema::TypeRef receiver_type,
        sema::TypeRef argument_type,
        sema::TypeRef ret,
        const Place& dest,
        sema::TypeRef dest_type,
        base::Span span
    );
    void lower_logical_into(const Place& dest, sema::TypeRef dest_type, front::ExprId id);
    void lower_branch(front::ExprId condition, BlockId then_block, BlockId else_block);
    void emit_arith(
        BinaryOp op,
        const Operand& lhs,
        const Operand& rhs,
        sema::TypeRef type,
        const Place& dest,
        base::Span span
    );
    void emit_checked(
        BinaryOp op,
        const Operand& lhs,
        const Operand& rhs,
        const Place& dest,
        base::Span span
    );
    [[nodiscard]] bool is_checked_type(sema::TypeRef type) const;
    [[nodiscard]] bool
    constant_shift_safe(BinaryOp op, const Operand& count, sema::TypeRef value_type) const;
    [[nodiscard]] bool
    fits_statically(const Operand& operand, sema::TypeKind from, sema::TypeKind to) const;
    void emit_guard(const Operand& condition, base::Span span);
    void lower_checked_int_cast(
        const Place& dest,
        sema::TypeRef dest_type,
        const Operand& operand,
        sema::TypeRef from,
        sema::TypeRef to,
        base::Span span
    );

    void lower_if_into(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        const front::IfExpr& expr
    );
    void lower_while(const front::WhileExpr& expr, base::Span span);
    void lower_loop_into(
        const Place& dest,
        sema::TypeRef dest_type,
        const front::LoopExpr& expr,
        base::Span span
    );
    void lower_for(front::ExprId id, const front::ForExpr& expr, base::Span span);
    void
    lower_range_for(const front::ForExpr& expr, const front::RangeExpr& range, base::Span span);
    void lower_sequence_for(const front::ForExpr& expr, base::Span span);
    void lower_indexed_loop(
        const front::ForExpr& expr,
        const Place& container,
        sema::TypeRef element,
        ItemMode mode,
        base::Span span
    );
    void lower_viewed_for(front::ExprId id, const front::ForExpr& expr, base::Span span);
    void lower_protocol_for(front::ExprId id, const front::ForExpr& expr, base::Span span);
    void lower_break(const front::BreakExpr& expr, base::Span span);
    void lower_continue(const front::ContinueExpr& expr, base::Span span);
    void lower_return(front::ExprId value, base::Span span);
    void emit_closure_early_return(base::Span span);
    [[nodiscard]] LoopFrame* find_frame(std::optional<base::Symbol> label);
    [[nodiscard]] bool jump_allowed(const LoopFrame* frame, base::Span span, std::string_view what);
    void enter_loop(const LoopFrame& frame);
    void leave_loop();

    void lower_match_into(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        const front::MatchExpr& expr
    );
    void test_pattern(front::PatternId id, const Place& place, sema::TypeRef type, BlockId fail);
    void bind_pattern(
        front::PatternId id,
        const Place& place,
        sema::TypeRef type,
        front::BindingMode default_mode = front::BindingMode::Value
    );
    [[nodiscard]] front::BindingMode
    pattern_mode(front::BindingMode current, sema::TypeRef type) const;
    void test_variant(const Place& place, std::uint32_t variant, BlockId fail);
    void test_literal(
        const front::LiteralPattern& pattern,
        const Place& place,
        sema::TypeRef type,
        BlockId fail,
        base::Span span
    );
    void test_constructor(
        front::PatternId id,
        const sema::Resolution& resolution,
        std::span<const front::PatternId> elements,
        const Place& place,
        sema::TypeRef type,
        BlockId fail
    );
    void test_struct_pattern(
        front::PatternId id,
        const front::StructPattern& pattern,
        const Place& place,
        sema::TypeRef type,
        BlockId fail
    );
    void test_or_pattern(
        front::PatternId id,
        const front::OrPattern& pattern,
        const Place& place,
        sema::TypeRef type,
        BlockId fail
    );
    void bind_constructor(
        const sema::Resolution& resolution,
        std::span<const front::PatternId> elements,
        const Place& place,
        sema::TypeRef type,
        front::BindingMode default_mode
    );
    void bind_struct_pattern(
        front::PatternId id,
        const front::StructPattern& pattern,
        const Place& place,
        sema::TypeRef type,
        front::BindingMode default_mode
    );
    void bind_or_pattern(
        front::PatternId id,
        const front::OrPattern& pattern,
        const Place& place,
        sema::TypeRef type,
        front::BindingMode default_mode
    );
    void bind_local(
        std::uint32_t local,
        const Place& place,
        sema::TypeRef type,
        base::Span span,
        front::BindingMode mode = front::BindingMode::Value
    );
    [[nodiscard]] bool has_bindings(front::PatternId id, std::size_t depth) const;
    [[nodiscard]] Place variant_field(
        const Place& place,
        sema::TypeRef type,
        sema::VariantRef variant,
        std::uint32_t field,
        sema::TypeRef& field_type
    );
    [[nodiscard]] Place struct_field(
        const Place& place,
        sema::TypeRef type,
        std::uint32_t field,
        sema::TypeRef& field_type
    );
    void register_uninitialized_local(const front::LetStmt& let, base::Span span);
    void register_pattern_locals(front::PatternId id, std::size_t depth);
    void finish_pattern(front::PatternId id, const Place& place, sema::TypeRef type);
    [[nodiscard]] bool through_raw_deref(const Place& place) const;
    [[nodiscard]] bool irrefutable_pattern(front::PatternId id, std::size_t depth) const;
    void release_failed_linear_pattern(
        front::PatternId id,
        const Place& place,
        sema::TypeRef type,
        base::Span span
    );
    void forget_consumed(const Place& place, sema::TypeRef type, base::Span span);
    void settle_pattern(front::PatternId id, const Place& place, sema::TypeRef type);
    void settle_destructure(front::PatternId id, const Place& place, sema::TypeRef type);
    void collect_leftovers(
        front::PatternId id,
        const Place& place,
        sema::TypeRef type,
        bool& moved,
        bool& complete,
        std::size_t depth,
        front::BindingMode default_mode
    );
    void collect_variant_leftovers(
        front::PatternId id,
        const front::VariantPattern& pattern,
        const Place& place,
        sema::TypeRef type,
        bool& moved,
        bool& complete,
        std::size_t depth,
        front::BindingMode default_mode
    );
    void collect_record_leftovers(
        front::PatternId id,
        const front::StructPattern& pattern,
        const Place& place,
        sema::TypeRef type,
        bool& moved,
        bool& complete,
        std::size_t depth,
        front::BindingMode default_mode
    );

    void lower_call_into(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        const front::CallExpr& expr
    );
    void lower_method_call_into(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        const front::MethodCallExpr& expr
    );
    void lower_path_call(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        const sema::Resolution& resolution,
        std::span<const front::ExprId> args,
        front::ExprId block,
        front::List<front::TypeId> generics
    );
    void lower_instance_call(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        const front::MethodCallExpr& expr
    );
    void lower_intrinsic(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        sema::DefId def,
        std::span<const front::ExprId> args,
        front::List<front::TypeId> generics
    );
    [[nodiscard]] bool prepare_call(front::ExprId id, PreparedCall& out);
    void emit_call(
        const PreparedCall& call,
        const Place& dest,
        sema::TypeRef dest_type,
        base::Span span,
        bool early_scope = false
    );
    struct EarlyScope {
        LocalId leave;
        Place previous_flag;
        Place previous_slot;
        bool active = false;
    };

    [[nodiscard]] bool block_early_returns(front::ExprId block) const;
    [[nodiscard]] Place early_return_slot(sema::TypeRef type, base::Span span);
    [[nodiscard]] EarlyScope enter_early_scope(base::Span span);
    void emit_early_check(const EarlyScope& scope, const Place& result, base::Span span);
    void lower_direct_call(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        sema::DefId def,
        const sema::FnSig& sig,
        sema::TypeRef callee_type,
        std::optional<front::ExprId> receiver,
        std::span<const front::ExprId> args,
        front::ExprId block,
        front::List<front::TypeId> generics,
        sema::TypeRef static_self = {}
    );
    [[nodiscard]] bool build_direct_call(
        front::ExprId id,
        sema::DefId def,
        const sema::FnSig& sig,
        sema::TypeRef callee_type,
        std::optional<front::ExprId> receiver,
        std::span<const front::ExprId> args,
        front::ExprId block,
        front::List<front::TypeId> generics,
        PreparedCall& out,
        sema::TypeRef static_self = {}
    );
    [[nodiscard]] List<TypeArg>
    interface_generic_args(sema::TypeRef receiver, sema::DefId interface);
    [[nodiscard]] List<TypeArg>
    explicit_type_args(const sema::FnSig& sig, front::List<front::TypeId> generics);
    [[nodiscard]] Operand receiver_operand(front::ExprId receiver, const sema::FnSig& sig);
    [[nodiscard]] Operand slice_view_receiver(front::ExprId receiver, front::Receiver mode);
    [[nodiscard]] bool needs_slice_view(front::ExprId receiver, const sema::FnSig& sig) const;
    [[nodiscard]] CtorTarget ctor_of(const sema::Resolution& resolution) const;
    [[nodiscard]] std::optional<sema::VariantRef> ctor_of_call(front::ExprId id) const;
    [[nodiscard]] List<TypeArg> infer_type_args(
        const sema::FnSig& sig,
        std::span<const sema::TypeRef> params,
        sema::TypeRef ret,
        sema::TypeRef callee_type,
        sema::TypeRef receiver
    );
    void match_types(
        const sema::FnSig& sig,
        const OwnerGenerics& owner,
        sema::TypeRef generic,
        sema::TypeRef actual
    );
    void infer_bounds(const sema::FnSig& sig, const OwnerGenerics& owner);
    [[nodiscard]] OwnerGenerics owner_generics(const sema::FnSig& sig) const;

    void lower_variant_into(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        sema::VariantRef variant,
        std::span<const front::ExprId> args
    );
    void lower_struct_literal_into(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        const front::StructLiteralExpr& expr
    );
    void lower_array_into(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        const front::ArrayExpr& expr
    );
    void lower_try_into(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        const front::TryExpr& expr
    );

    [[nodiscard]] Operand
    convert_error(sema::DefId from, const Operand& payload, sema::TypeRef target, base::Span span);

    void register_defer(const front::DeferStmt& defer, base::Span span);
    void register_drop(LocalId local, base::Span span);
    void register_local(LocalId local, base::Span span, bool owns_value);
    void push_entry(CleanupEntry entry);
    void emit_cleanups(
        std::size_t down_to,
        ExitKind kind,
        base::Span exit = {},
        Leaves leaves = Leaves::Scope
    );
    void emit_release(const Place& place, sema::TypeRef type, base::Span span, base::Span exit);
    void emit_format_intrinsic(
        const Place& dest,
        sema::TypeRef dest_type,
        front::ExprId id,
        std::span<const front::ExprId> args,
        std::string_view name,
        base::Span span
    );
    void emit_synthetic_call(
        const Place& dest,
        sema::TypeRef dest_type,
        sema::DefId def,
        std::span<const Operand> args,
        base::Span span
    );
    [[nodiscard]] Operand
    borrow_value(const Place& place, sema::TypeRef value_type, bool is_mut, base::Span span);
    [[nodiscard]] sema::DefId
    find_std_helper(std::string_view module_path, std::string_view name) const;
    void emit_forget(const Place& place, sema::TypeRef type, base::Span span);
    void emit_overwrite_release(const Place& place, sema::TypeRef type, base::Span span);
    void emit_deferred(const CleanupEntry& entry);
    void pop_scope(std::size_t mark, base::Span exit = {});
    [[nodiscard]] std::vector<CleanupEntry> held_since(std::size_t mark) const;
    void run_held(const std::vector<CleanupEntry>& held);
    void emit_return(ReturnClass cls, base::Span span);
    void emit_return_edge(ExitKind kind, base::Span span);
    [[nodiscard]] ReturnClass classify_return(front::ExprId value) const;
    [[nodiscard]] bool has_pending_errdefer() const;
    [[nodiscard]] bool is_fallible_return() const;
    [[nodiscard]] std::uint32_t error_variant(sema::TypeRef type) const;

    const LowerContext& ctx_;
    const sema::Package& package_;
    const sema::Typed& typed_;
    std::uint32_t unit_;
    const front::Ast& ast_;
    const sema::UnitResolution& res_;
    const sema::UnitTypes& facts_;
    Body& body_;
    BodyBuilder builder_;
    CopyOracle copy_;
    sema::LocalRange range_;
    sema::TypeRef ret_type_;
    sema::TypeRef outer_return_type_;
    const sema::ClosureInfo* closure_ = nullptr;
    std::uint32_t closure_id_ = 0;
    std::vector<LocalId> capture_locals_;
    front::ItemId owner_item_;
    std::vector<PendingClosure> pending_;
    front::Receiver receiver_ = front::Receiver::None;
    std::vector<Projection> proj_;
    std::vector<CleanupEntry> cleanup_;
    std::vector<LoopFrame> loops_;
    std::vector<OrChoice> choices_;
    std::vector<Place> leftovers_;
    std::vector<Operand> operands_;
    std::vector<TypeArg> found_;
    std::vector<std::uint64_t> reported_;
    std::size_t depth_ = 0;
    std::size_t in_defer_ = 0;
    base::Span statement_span_;
    base::Span implicit_exit_;
    bool suppress_early_checks_ = false;
    bool guard_peek_ = false;
    bool guard_peeked_move_ = false;
    std::size_t defer_loop_floor_ = 0;
};

class FunctionLowerer::DepthGuard {
  public:
    explicit DepthGuard(FunctionLowerer& lowerer) : lowerer_(lowerer) {
        ++lowerer.depth_;
    }

    DepthGuard(const DepthGuard&) = delete;
    DepthGuard& operator=(const DepthGuard&) = delete;

    ~DepthGuard() {
        --lowerer_.depth_;
    }

    [[nodiscard]] bool ok() const {
        return lowerer_.depth_ <= max_lower_depth;
    }

  private:
    FunctionLowerer& lowerer_;
};

}
