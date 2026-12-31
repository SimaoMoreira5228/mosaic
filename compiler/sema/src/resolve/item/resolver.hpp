#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "ast/ast.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/package.hpp"
#include "resolve/item/scope.hpp"
#include "resolve/resolution.hpp"
#include "span.hpp"

namespace mosaic::sema {

inline constexpr std::size_t max_resolve_depth = 2048;

[[nodiscard]] UnitResolution resolve_unit(
    const Package& package,
    std::uint32_t unit,
    const base::Interner& interner,
    base::Diagnostics& diagnostics
);

class Resolver {
  public:
    Resolver(
        const Package& package,
        std::uint32_t unit,
        const base::Interner& interner,
        UnitResolution& out,
        base::Diagnostics& diagnostics
    );

    void resolve_all();

  private:
    struct ExprVisitor;
    struct ItemVisitor;
    struct PatternVisitor;
    class DepthGuard;

    enum class NameMode : std::uint8_t {
        Value,
        Type,
    };

    struct GenericEntry {
        base::Symbol name;
        std::uint32_t index = 0;
    };

    struct SelfContext {
        bool active = false;
        DefId type;
        DefId fields_owner;
    };

    [[nodiscard]] const front::Ast& ast() const {
        return package_.ast(unit_);
    }

    [[nodiscard]] base::FileId file() const {
        return package_.units[unit_].file;
    }

    [[nodiscard]] std::string_view text(base::Symbol symbol) const {
        return interner_.resolve(symbol);
    }

    void error(std::string_view code, base::Span span, std::string message);
    void report_depth(base::Span span);

    void resolve_item(front::ItemId id);
    void resolve_fn(front::ItemId id, const front::FnItem& fn);
    void resolve_struct(front::ItemId id, const front::StructItem& decl);
    void resolve_enum(front::ItemId id, const front::EnumItem& decl);
    void resolve_interface(front::ItemId id, const front::InterfaceItem& decl);
    void resolve_extend(front::ItemId id, const front::ExtendItem& decl);
    void resolve_methods(std::span<const front::ItemId> methods);
    void resolve_fields(std::span<const front::Field> fields);
    void begin_body();
    void finish_body(front::ItemId owner);
    void declare_generics(front::List<front::GenericParam> generics);
    void resolve_bounds(front::List<front::GenericParam> generics);
    void bind_params(front::List<front::Param> params);
    std::uint32_t bind_local(
        base::Symbol name,
        base::Span span,
        base::Span name_span,
        LocalKind kind,
        bool is_mut
    );

    void resolve_type(front::TypeId id, bool allow_const = false);
    void resolve_types(front::List<front::TypeId> types);
    void resolve_type_arguments(front::List<front::TypeId> types);
    void check_type_kind(const Resolution& resolution, base::Span span);
    void check_constructor_kind(const Resolution& resolution, base::Span span);
    void report_wrong_kind(const Resolution& resolution, base::Span span, std::string_view wanted);

    [[nodiscard]] Resolution resolve_name(base::Symbol name, base::Span span, NameMode mode);
    [[nodiscard]] Resolution
    resolve_segments(base::Span span, std::span<const base::Symbol> segments, NameMode mode);
    [[nodiscard]] Resolution
    resolve_member(const Resolution& base, base::Symbol name, base::Span span);
    [[nodiscard]] Resolution find_field(base::Symbol name) const;
    void report_unresolved_name(base::Symbol name, base::Span span, NameMode mode);
    void report_unresolved_member(const Resolution& base, base::Symbol name, base::Span span);
    void report_private(const Resolution& resolution, base::Span span);

    void resolve_expr(front::ExprId id);
    void resolve_exprs(front::List<front::ExprId> exprs);
    void resolve_self_value(front::ExprId id, base::Span span);
    void resolve_member_access(front::ExprId id, front::ExprId base, base::Symbol name);
    void resolve_struct_literal(front::ExprId id, const front::StructLiteralExpr& literal);
    void resolve_block(const front::BlockExpr& block);
    void resolve_stmt(front::StmtId id);
    void resolve_let(const front::LetStmt& let);
    void resolve_if(const front::IfExpr& expr);
    void resolve_while(const front::WhileExpr& expr);
    void resolve_for(const front::ForExpr& expr);
    void resolve_match(const front::MatchExpr& expr);
    void resolve_closure(front::ExprId id, const front::ClosureExpr& expr, base::Span span);

    void resolve_pattern(front::PatternId id);
    void resolve_binding_pattern(front::PatternId id, const front::BindingPattern& pattern);
    [[nodiscard]] std::uint32_t
    bind_pattern_name(base::Symbol name, base::Span span, base::Span name_span, bool is_mut);
    void
    resolve_pattern_path(front::PatternId id, base::Span span, front::List<base::Symbol> segments);
    void resolve_field_patterns(front::List<front::FieldPattern> fields);
    void resolve_or_pattern(const front::OrPattern& pattern);

    const Package& package_;
    std::uint32_t unit_;
    ModuleId module_;
    const base::Interner& interner_;
    UnitResolution& out_;
    base::Diagnostics& diagnostics_;
    Scope scope_;
    std::vector<GenericEntry> generics_;
    std::vector<base::Symbol> candidates_;
    SelfContext self_;
    std::size_t depth_ = 0;
    std::size_t or_start_ = 0;
    bool or_later_ = false;
    bool pattern_mut_ = false;
    bool depth_reported_ = false;
};

class Resolver::DepthGuard {
  public:
    explicit DepthGuard(Resolver& resolver) : resolver_(resolver) {
        ++resolver.depth_;
    }

    DepthGuard(const DepthGuard&) = delete;
    DepthGuard& operator=(const DepthGuard&) = delete;

    ~DepthGuard() {
        --resolver_.depth_;
    }

    [[nodiscard]] bool ok() const {
        return resolver_.depth_ <= max_resolve_depth;
    }

  private:
    Resolver& resolver_;
};

}
