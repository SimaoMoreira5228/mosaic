#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#include "ast/ast.hpp"
#include "ast/ids.hpp"
#include "interner.hpp"

namespace mosaic::front {

template <typename Node>
inline constexpr bool is_spine_node = std::is_same_v<Node, BinaryExpr> ||
    std::is_same_v<Node, CastExpr> || std::is_same_v<Node, CallExpr> ||
    std::is_same_v<Node, MethodCallExpr> || std::is_same_v<Node, FieldExpr> ||
    std::is_same_v<Node, IndexExpr> || std::is_same_v<Node, SliceExpr>;

class Dumper {
  public:
    Dumper(const Ast& ast, const base::Interner& interner) : ast_(ast), interner_(interner) {
    }

    std::string take() {
        return std::move(out_);
    }

    void module();
    void expr(ExprId id);
    void type(TypeId id);
    void pattern(PatternId id);

  private:
    void name(base::Symbol symbol);
    void string_name(base::Symbol symbol);
    void path(List<base::Symbol> segments);
    void open(std::string_view tag);
    void close();
    void space();
    void child(ExprId id);
    void optional_child(ExprId id);
    void optional_type(TypeId id);
    void optional_label(std::optional<base::Symbol> label);
    void expr_list(List<ExprId> list);
    void type_args(List<TypeId> list);
    void type_list(List<TypeId> list);
    void emit(const Import& import);
    [[nodiscard]] static ExprId spine_child(const ExprData& data);
    void spine_open(const BinaryExpr& node);
    void spine_open(const CastExpr& node);
    void spine_open(const CallExpr& node);
    void spine_open(const MethodCallExpr& node);
    void spine_open(const FieldExpr& node);
    void spine_open(const IndexExpr& node);
    void spine_open(const SliceExpr& node);
    void spine_close(const BinaryExpr& node);
    void spine_close(const CastExpr& node);
    void spine_close(const CallExpr& node);
    void spine_close(const MethodCallExpr& node);
    void spine_close(const FieldExpr& node);
    void spine_close(const IndexExpr& node);
    void spine_close(const SliceExpr& node);
    void attr_list(List<Attr> list);
    void emit(const LiteralExpr& node);
    void emit(const NameExpr& node);
    void emit(const SelfExpr&);
    void emit(const UnaryExpr& node);
    void emit(const StructLiteralExpr& node);
    void emit(const TryExpr& node);
    void emit(const RangeExpr& node);
    void emit(const ArrayExpr& node);
    void emit(const BlockExpr& node);
    void emit(const ClosureExpr& node);
    void emit(const IfExpr& node);
    void emit(const MatchExpr& node);
    void emit(const LoopExpr& node);
    void emit(const WhileExpr& node);
    void emit(const ForExpr& node);
    void emit(const ReturnExpr& node);
    void emit(const BreakExpr& node);
    void emit(const ContinueExpr& node);
    void emit(const ErrorExpr&);
    void stmt(StmtId id);
    void emit(const LetStmt& node);
    void emit(const DeferStmt& node);
    void emit(const ExprStmt& node);
    void emit(const ItemStmt& node);
    void emit(const PathType& node);
    void emit(const RefType& node);
    void emit(const RawType& node);
    void emit(const ArrayType& node);
    void emit(const FnPtrType& node);
    void emit(const ConstType& node);
    void emit(const ErrorType&);
    void emit(const WildcardPattern&);
    void emit(const BindingPattern& node);
    void emit(const LiteralPattern& node);
    void emit(const PathPattern& node);
    void emit(const VariantPattern& node);
    void emit(const StructPattern& node);
    void emit(const OrPattern& node);
    void emit(const ErrorPattern&);
    void generics(List<GenericParam> list);
    void conformance(List<TypeId> list);
    void typed_field(const Field& field);
    void members(List<ItemId> methods, int depth);
    void indent(int depth);
    void item(ItemId id, int depth);
    void item_head(std::string_view tag, const Item& owner);
    void emit(const FnItem& node, const Item& owner, int);
    void emit(const StructItem& node, const Item& owner, int depth);
    void emit(const EnumItem& node, const Item& owner, int);
    void emit(const InterfaceItem& node, const Item& owner, int depth);
    void emit(const ExtendItem& node, const Item& owner, int depth);
    void emit(const ConstItem& node, const Item& owner, int);
    void emit(const TypeAliasItem& node, const Item& owner, int);
    void emit(const TestItem& node, const Item& owner, int);
    void emit(const ErrorItem&, const Item&, int);

    const Ast& ast_;
    const base::Interner& interner_;
    std::string out_;
    std::vector<ExprId> spine_;
};

}
