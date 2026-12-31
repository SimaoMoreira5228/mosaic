#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "ast/ast.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/resolve.hpp"
#include "types/core/typed.hpp"
#include "types/lower/const_eval.hpp"
#include "types/lower/finalize.hpp"
#include "types/lower/infer.hpp"
#include "types/lower/lower.hpp"
#include "types/lower/subst.hpp"
#include "types/print/print.hpp"

namespace mosaic::sema {

inline constexpr std::size_t max_check_depth = 2048;

struct CheckContext {
    const Resolved& resolved;
    const base::Interner& interner;
    base::Diagnostics& diagnostics;
    Typed& typed;
    const TypeLowerer& lowerer;
};

enum class PlaceKind : std::uint8_t {
    Mutable,
    Immutable,
    Shared,
    NotPlace,
};

struct PlaceInfo {
    PlaceKind kind = PlaceKind::Mutable;
    base::Symbol name;

    [[nodiscard]] static PlaceInfo of(PlaceKind kind) {
        PlaceInfo info;
        info.kind = kind;
        return info;
    }
};

struct LoopFrame {
    std::optional<base::Symbol> label;
    bool is_loop = false;
    bool has_break = false;
    TypeRef break_type;
};

struct LiteralCheck {
    TypeRef type;
    std::uint64_t value = 0;
    bool negated = false;
    base::Span span;
};

struct BoundCheck {
    TypeRef type;
    DefId interface;
    base::Span span;
    TypeRef fn_sig;
    bool affine = false;
    TypeRef arena_allocator;
};

struct ArrayRepeatCheck {
    TypeRef type;
    base::Span span;
};

struct ClosureFrame {
    std::uint32_t id = 0;
    std::uint32_t first = 0;
};

struct PendingCapture {
    std::uint32_t closure = 0;
    std::uint32_t local = 0;
    bool mutated = false;
};

struct FieldHit {
    TypeRef type;
    std::uint32_t index = 0;
    bool found = false;
    bool opaque = false;
    std::string_view deprecated;

    [[nodiscard]] static FieldHit
    found_at(TypeRef type, std::uint32_t index, std::string_view deprecated = {}) {
        FieldHit hit;
        hit.type = type;
        hit.index = index;
        hit.found = true;
        hit.deprecated = deprecated;
        return hit;
    }

    [[nodiscard]] static FieldHit opaque_hit() {
        FieldHit hit;
        hit.opaque = true;
        return hit;
    }
};

struct MethodHit {
    DefId def;
    const FnSig* sig = nullptr;
    TypeRef receiver;
    bool opaque = false;
    bool intrinsic = false;

    [[nodiscard]] static MethodHit found(DefId def, const FnSig* sig, TypeRef receiver) {
        MethodHit hit;
        hit.def = def;
        hit.sig = sig;
        hit.receiver = receiver;
        return hit;
    }

    [[nodiscard]] static MethodHit opaque_hit() {
        MethodHit hit;
        hit.opaque = true;
        return hit;
    }

    [[nodiscard]] static MethodHit intrinsic_hit() {
        MethodHit hit;
        hit.intrinsic = true;
        return hit;
    }
};

class BodyChecker {
  public:
    BodyChecker(CheckContext& context, std::uint32_t unit, bool isolated = false);

    void check_fn(front::ItemId item, const FnSig& sig);
    void check_const(front::ItemId item, DefId def);
    void check_test(front::ItemId item);
    void merge_isolated_types(TypeTable& global);

  private:
    struct ExprVisitor;
    class DepthGuard;

    [[nodiscard]] const front::Ast& ast() const {
        return package_.ast(unit_);
    }

    [[nodiscard]] const Typed& typed() const {
        return ctx_.typed;
    }

    [[nodiscard]] std::string_view text(base::Symbol symbol) const {
        return ctx_.interner.resolve(symbol);
    }

    [[nodiscard]] static TypeRef primitive(TypeKind kind) {
        return TypeTable::primitive(kind);
    }

    [[nodiscard]] TypeKind kind(TypeRef type) {
        return types_.kind(infer_.resolve(type));
    }

    [[nodiscard]] std::string show(TypeRef type) {
        return printer_.show(type);
    }

    [[nodiscard]] base::Span span_of(front::ExprId id) const {
        return ast().exprs[id].span;
    }

    void error(std::string_view code, base::Span span, std::string message);
    void warning(std::string_view code, base::Span span, std::string message);
    void note(std::string_view code, base::Span span, std::string message);

    void begin_body(front::ItemId item);
    void finish_body();
    void report_literals(Finalizer& finalizer);
    void report_bounds(Finalizer& finalizer);
    void report_repeats(Finalizer& finalizer);
    void report_uninferred();
    [[nodiscard]] bool has_unresolved(TypeRef type, std::size_t depth);
    void bind_params(const FnSig& sig, const front::FnItem& fn);
    void check_param_defaults(const FnSig& sig, const front::FnItem& fn);
    [[nodiscard]] bool supported_default_expr(front::ExprId id) const;
    void check_body_type(front::ExprId body, TypeRef expected);

    [[nodiscard]] TypeRef check_expr(front::ExprId id);
    void record(front::ExprId id, TypeRef type);
    [[nodiscard]] TypeRef check_literal(front::ExprId id, const front::Literal& literal);
    [[nodiscard]] TypeRef
    literal_type(const front::Literal& literal, bool negated, base::Span span);
    [[nodiscard]] TypeRef check_name(front::ExprId id, const front::NameExpr& expr);
    [[nodiscard]] TypeRef check_self(front::ExprId id);
    [[nodiscard]] TypeRef check_block(const front::BlockExpr& block);
    void check_stmt(front::StmtId id, bool& diverges);
    void check_let(const front::LetStmt& let);
    [[nodiscard]] TypeRef check_array(const front::ArrayExpr& expr);
    [[nodiscard]] std::optional<TypeRef> const_param_ref(front::ExprId expr);
    [[nodiscard]] TypeRef check_closure(front::ExprId id, const front::ClosureExpr& expr);
    void check_block_unhinted(front::ExprId block);
    void check_block_against(front::ExprId block, TypeRef param);
    [[nodiscard]] TypeRef fn_hint_of(TypeRef param);
    [[nodiscard]] TypeRef fn_bound_of_param(TypeRef param) const;
    void note_capture(std::uint32_t local, bool mutated) {
        if (!closure_frames_.empty()) {
            record_capture(local, mutated);
        }
    }

    void record_capture(std::uint32_t local, bool mutated);
    void note_mutation(front::ExprId place);
    void note_early_return();
    void finish_closures(Finalizer& finalizer);

    [[nodiscard]] TypeRef
    value_of(const Resolution& resolution, base::Span span, front::List<front::TypeId> generics);
    [[nodiscard]] TypeRef
    value_of_def(DefId def, base::Span span, front::List<front::TypeId> generics);
    [[nodiscard]] TypeRef self_field(const Resolution& resolution, base::Span span);
    [[nodiscard]] TypeRef variant_value(VariantRef variant, base::Span span);
    void warn_deprecated_field(const Payload& field, base::Span span);
    void warn_deprecated_variant(const VariantInfo& variant, base::Span span);
    [[nodiscard]] TypeRef instantiate(
        const FnSig& sig,
        front::List<front::TypeId> explicit_args,
        base::Span span,
        TypeRef receiver
    );
    void add_bounds(
        std::uint32_t unit,
        front::List<front::GenericParam> generics,
        std::size_t first_arg,
        base::Span span
    );
    void
    instantiate_extend(const FnSig& sig, Substitution& subst, base::Span span, TypeRef receiver);
    [[nodiscard]] VariantRef variant_of(DefId def) const;
    [[nodiscard]] DefId owner_adt(DefId owner) const;
    [[nodiscard]] const FnSig* sig_of(const Resolution& resolution) const;
    [[nodiscard]] TypeRef fresh() {
        return infer_.fresh(VarKind::General);
    }

    [[nodiscard]] TypeRef check_call(front::ExprId id, const front::CallExpr& expr);
    [[nodiscard]] TypeRef check_method_call(front::ExprId id, const front::MethodCallExpr& expr);
    [[nodiscard]] TypeRef check_path_call(front::ExprId id, const front::MethodCallExpr& expr);
    [[nodiscard]] TypeRef check_instance_call(front::ExprId id, const front::MethodCallExpr& expr);
    [[nodiscard]] TypeRef
    check_type_param_call(front::ExprId id, const front::MethodCallExpr& expr);
    [[nodiscard]] TypeRef check_pointer_memory(
        std::string_view name,
        base::Span span,
        std::span<const front::ExprId> args
    );
    [[nodiscard]] TypeRef check_wrapping(std::span<const front::ExprId> args);
    [[nodiscard]] TypeRef
    check_view_parts(std::string_view name, base::Span span, std::span<const front::ExprId> args);
    [[nodiscard]] TypeRef
    check_slice_parts(std::string_view name, base::Span span, std::span<const front::ExprId> args);
    [[nodiscard]] TypeRef
    check_c_string_raw(std::string_view name, base::Span span, std::span<const front::ExprId> args);
    [[nodiscard]] TypeRef apply_fn(
        TypeRef callee,
        base::Span span,
        std::span<const front::ExprId> args,
        front::ExprId block,
        bool variant_ctor,
        const FnSig* sig,
        std::string_view function_name
    );
    [[nodiscard]] bool c_vararg_compatible(TypeRef type);
    void check_c_format(
        std::string_view function_name,
        std::span<const front::ExprId> args,
        std::size_t fixed,
        base::Span span
    );
    [[nodiscard]] TypeRef check_intrinsic(
        DefId def,
        base::Span span,
        std::span<const front::ExprId> args,
        front::List<front::TypeId> generics
    );
    [[nodiscard]] TypeRef check_format_intrinsic(
        std::string_view name,
        base::Span span,
        std::span<const front::ExprId> args
    );
    [[nodiscard]] DefId find_std_def(std::string_view module_path, std::string_view name) const;
    void check_args_only(std::span<const front::ExprId> args);
    void require_unsafe(base::Span span, std::string_view what, bool allow_permissive = true);
    [[nodiscard]] bool in_unsafe() const {
        return unsafe_depth_ > 0;
    }

    [[nodiscard]] MethodHit find_method(TypeRef receiver, base::Symbol name, base::Span span);
    [[nodiscard]] std::vector<TypeRef> bound_arguments(TypeRef receiver, DefId interface);
    [[nodiscard]] MethodHit find_bound_method(TypeRef param, base::Symbol name, base::Span span);
    [[nodiscard]] DefId
    find_interface_method(DefId interface, base::Symbol name, std::size_t depth) const;
    [[nodiscard]] TypeRef
    check_struct_literal(front::ExprId id, const front::StructLiteralExpr& expr);
    [[nodiscard]] TypeRef check_field(front::ExprId id, const front::FieldExpr& expr);
    [[nodiscard]] FieldHit find_field(TypeRef base, base::Symbol name, base::Span span);
    [[nodiscard]] TypeRef check_index(front::ExprId id, const front::IndexExpr& expr);
    [[nodiscard]] TypeRef check_slice(front::ExprId id, const front::SliceExpr& expr);
    [[nodiscard]] TypeRef check_range(const front::RangeExpr& expr);
    [[nodiscard]] TypeRef index_operand(front::ExprId index);
    [[nodiscard]] std::optional<std::uint64_t> constant_index(front::ExprId index) const;
    void
    check_constant_bounds(TypeRef base, front::ExprId lower, front::ExprId upper, bool is_slice);

    [[nodiscard]] TypeRef check_unary(front::ExprId id, const front::UnaryExpr& expr);
    [[nodiscard]] TypeRef check_binary(front::ExprId id, const front::BinaryExpr& expr);
    [[nodiscard]] TypeRef check_assign(front::ExprId id, const front::BinaryExpr& expr);
    [[nodiscard]] TypeRef check_cast(const front::CastExpr& expr);
    [[nodiscard]] bool supports_operator(front::BinaryOp op, TypeRef type);
    [[nodiscard]] DefId
    operator_method(front::BinaryOp op, TypeRef type, base::Span span, bool report);
    [[nodiscard]] DefId operator_interface(front::BinaryOp op) const;
    [[nodiscard]] static bool overloadable_operator(front::BinaryOp op);
    [[nodiscard]] PlaceInfo place_of(front::ExprId id);
    void require_mutable_place(front::ExprId id, base::Span span, std::string_view action);
    void report_place(const PlaceInfo& place, base::Span span, std::string_view action);
    [[nodiscard]] bool castable(TypeRef from, TypeRef to);

    [[nodiscard]] TypeRef check_if(const front::IfExpr& expr);
    [[nodiscard]] TypeRef check_while(const front::WhileExpr& expr);
    [[nodiscard]] TypeRef check_for(front::ExprId id, const front::ForExpr& expr);
    [[nodiscard]] TypeRef range_element(const front::RangeExpr& range, base::Span span);
    [[nodiscard]] TypeRef iteration_element(front::ExprId loop, TypeRef iterable, base::Span span);
    [[nodiscard]] TypeRef viewed_element(front::ExprId loop, TypeRef iterable, base::Span span);
    [[nodiscard]] TypeRef protocol_element(front::ExprId loop, TypeRef iterable, base::Span span);
    [[nodiscard]] DefId iterator_interface();
    [[nodiscard]] TypeRef check_loop(const front::LoopExpr& expr);
    [[nodiscard]] TypeRef check_match(front::ExprId id, const front::MatchExpr& expr);
    [[nodiscard]] TypeRef check_return(const front::ReturnExpr& expr, base::Span span);
    [[nodiscard]] TypeRef check_break(const front::BreakExpr& expr, base::Span span);
    [[nodiscard]] TypeRef check_continue(const front::ContinueExpr& expr, base::Span span);
    [[nodiscard]] TypeRef check_try(front::ExprId id, const front::TryExpr& expr, base::Span span);
    [[nodiscard]] const FromImpl* find_conversion(TypeRef target, TypeRef source);
    [[nodiscard]] LoopFrame* find_loop(std::optional<base::Symbol> label, base::Span span);
    void check_condition(front::ExprId condition);
    void check_coverage(const front::MatchExpr& expr, TypeRef scrutinee, base::Span span);

    void check_pattern(
        front::PatternId id,
        TypeRef expected,
        front::BindingMode default_mode = front::BindingMode::Value
    );
    void check_constructor(
        front::PatternId id,
        const Resolution& resolution,
        std::span<const front::PatternId> elements,
        TypeRef expected,
        base::Span span,
        front::BindingMode default_mode
    );
    void check_struct_pattern(
        front::PatternId id,
        const front::StructPattern& pattern,
        TypeRef expected,
        front::BindingMode default_mode
    );
    [[nodiscard]] front::BindingMode
    peel_binding_mode(TypeRef expected, front::BindingMode current);
    void check_literal_pattern(
        front::PatternId id,
        const front::LiteralPattern& pattern,
        TypeRef expected
    );
    void bind_local_type(std::uint32_t local, TypeRef type, base::Span span);
    [[nodiscard]] TypeRef peel_references(TypeRef type);
    [[nodiscard]] TypeRef adt_for_variant(VariantRef variant, TypeRef expected, base::Span span);
    [[nodiscard]] std::vector<TypeRef> payload_types(TypeRef adt, std::span<const Payload> payload);

    [[nodiscard]] bool coerce(TypeRef actual, TypeRef expected, base::Span span);
    [[nodiscard]] TypeRef join(TypeRef lhs, TypeRef rhs, base::Span span);
    [[nodiscard]] bool
    satisfies(const TypeTable& table, TypeRef type, DefId interface, std::size_t depth);
    [[nodiscard]] bool param_has_bound(const TypeNode& param, DefId interface, std::size_t depth);
    [[nodiscard]] bool has_class(TypeRef type, InterfaceClass wanted);
    [[nodiscard]] bool adt_has_class(DefId adt, InterfaceClass wanted) const;
    [[nodiscard]] bool is_arena_type(TypeRef type);
    [[nodiscard]] bool param_is_copy(const TypeNode& param);
    [[nodiscard]] bool is_copy_type(TypeRef type, std::size_t depth);
    [[nodiscard]] TypeTable& report_table() {
        return isolated_ ? types_ : ctx_.typed.types;
    }
    [[nodiscard]] std::string show_report(TypeRef type);
    [[nodiscard]] bool is_allocator_param(const front::GenericParam& param, std::uint32_t unit);
    void add_arena_pairs(
        std::uint32_t unit,
        front::List<front::GenericParam> generics,
        std::size_t first_arg,
        base::Span span
    );
    void report_arena(const BoundCheck& bound, Finalizer& finalizer);

    CheckContext& ctx_;
    const Package& package_;
    std::uint32_t unit_;
    const UnitResolution& res_;
    UnitTypes& out_;
    TypeTable types_;
    Inference infer_;
    TypePrinter printer_;
    LocalRange range_;
    std::vector<TypeRef> locals_;
    std::vector<front::ExprId> touched_exprs_;
    std::vector<front::PatternId> touched_patterns_;
    std::vector<LoopFrame> loops_;
    std::vector<LiteralCheck> literals_;
    std::vector<BoundCheck> bounds_;
    std::vector<ArrayRepeatCheck> repeats_;
    std::vector<ClosureFrame> closure_frames_;
    std::vector<PendingCapture> pending_captures_;
    std::vector<Capture> capture_scratch_;
    std::size_t closure_base_ = 0;
    std::size_t loop_floor_ = 0;
    TypeRef block_hint_;
    std::vector<TypeRef> scratch_;
    TypeRef ret_;
    TypeRef self_;
    front::Receiver receiver_ = front::Receiver::None;
    std::size_t unsafe_depth_ = 0;
    DefId iterator_interface_;
    bool iterator_searched_ = false;
    bool permissive_ = false;
    std::size_t depth_ = 0;
    std::size_t errors_before_ = 0;
    bool depth_reported_ = false;
    bool isolated_ = false;
};

class BodyChecker::DepthGuard {
  public:
    explicit DepthGuard(BodyChecker& checker) : checker_(checker) {
        ++checker.depth_;
    }

    DepthGuard(const DepthGuard&) = delete;
    DepthGuard& operator=(const DepthGuard&) = delete;

    ~DepthGuard() {
        --checker_.depth_;
    }

    [[nodiscard]] bool ok() const {
        return checker_.depth_ <= max_check_depth;
    }

  private:
    BodyChecker& checker_;
};

}
