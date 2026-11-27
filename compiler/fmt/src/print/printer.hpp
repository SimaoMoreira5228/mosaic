#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <variant>
#include <vector>

#include "ast/ast.hpp"
#include "comments/cursor.hpp"
#include "doc/doc.hpp"
#include "lexer/token.hpp"

namespace mosaic::fmt {

enum class ListShape : std::uint8_t {
    Tight,
    Spaced,
};

enum class BlockStyle : std::uint8_t {
    Preserved,
    Closure,
};

struct ListSpec {
    front::TokenKind open = front::TokenKind::LeftParen;
    front::TokenKind close = front::TokenKind::RightParen;
    ListShape shape = ListShape::Tight;
    std::size_t count = 0;
    bool trailing_comma = true;
};

class Printer {
  public:
    Printer(
        const front::Ast& ast,
        std::string_view text,
        std::vector<front::Token> tokens,
        DocArena& arena
    );

    DocId print_module();

    [[nodiscard]] bool failed() const;

  private:
    DocId print_import(const front::Import& import);
    DocId print_path(front::List<base::Symbol> segments);
    DocId print_module_attrs(front::List<front::Attr> attrs);
    DocId print_separator(bool header_pair, bool blank);

    DocId print_item(front::ItemId id);
    DocId print_attrs(front::List<front::Attr> attrs);
    DocId print_attr(const front::Attr& attr);
    DocId print_raw_attrs();
    DocId print_raw_arguments();
    DocId print_fn(const front::FnItem& fn);
    DocId print_struct(const front::Item& item, const front::StructItem& node);
    DocId print_enum(const front::EnumItem& node);
    DocId print_variant(const front::Variant& variant);
    DocId print_interface(const front::Item& item, const front::InterfaceItem& node);
    DocId print_extend(const front::Item& item, const front::ExtendItem& node);
    DocId print_const(const front::ConstItem& node);
    DocId print_alias(const front::TypeAliasItem& node);
    DocId print_test(const front::TestItem& node);
    DocId print_field(const front::Field& field);
    DocId print_field_declaration(const front::Field& field);
    DocId print_generic_params(front::List<front::GenericParam> params);
    DocId print_bounds(front::List<front::TypeId> bounds);
    DocId print_conformance(front::List<front::TypeId> types);
    DocId print_params(const front::FnItem& fn);
    DocId print_receiver(front::Receiver receiver);
    DocId print_members(
        const front::Item& owner,
        std::span<const front::Field> fields,
        std::span<const front::ItemId> methods
    );
    [[nodiscard]] bool is_complex_member(front::ItemId id) const;

    DocId print_block(front::ExprId id, BlockStyle style, DocId header = DocId{});
    DocId print_closure(front::ExprId id);
    DocId print_block_body(
        const front::BlockExpr& block,
        std::uint32_t open_start,
        std::uint32_t close_end,
        DocId head,
        BlockStyle style,
        bool padded,
        DocId header
    );
    DocId print_statement(front::StmtId id);
    DocId print_let(const front::LetStmt& node);
    DocId print_defer(const front::DeferStmt& node);
    DocId print_terminator(front::ExprId expr);
    DocId print_stray_semicolons();
    [[nodiscard]] bool is_compact_body(const front::BlockExpr& block) const;
    [[nodiscard]] bool is_simple_entry(front::StmtId id) const;
    [[nodiscard]] bool is_block_like(front::ExprId id) const;

    DocId print_expr(front::ExprId id);
    DocId print_value(front::ExprId id);
    DocId print_expr_with(front::ExprId id, bool open_top);
    DocId print_wrapped(front::ExprId id, std::size_t wrappers);
    DocId print_expr_core(front::ExprId id, bool open_top);
    DocId print_leaf(front::ExprId id);
    DocId print_name(const front::NameExpr& node);
    DocId print_unary(const front::UnaryExpr& node);
    DocId print_array(const front::ArrayExpr& node);
    DocId print_trailing_block(front::ExprId block);
    DocId print_call_args(front::List<front::ExprId> args);
    DocId print_generic_args(front::List<front::TypeId> args);
    DocId print_struct_literal_fields(front::List<front::FieldInit> fields);

    DocId print_spine(front::ExprId id, bool open_top);
    DocId fold_postfix(DocId base, std::size_t begin, std::size_t end);
    DocId fold_binary(DocId base, std::size_t begin, std::size_t end, bool open);
    DocId fold_assign(DocId base, const front::BinaryExpr& node);
    DocId bracketed(DocId open, DocId inner, DocId close);
    DocId postfix_link(const front::Expr& expr, std::uint8_t& flags);
    [[nodiscard]] bool is_spine_expr(const front::Expr& expr) const;
    [[nodiscard]] bool is_postfix(const front::Expr& expr) const;
    [[nodiscard]] front::ExprId spine_child(const front::Expr& expr) const;
    [[nodiscard]] int spine_binary_level(front::ExprId id) const;

    DocId print_control(front::ExprId id);
    DocId print_if(const front::IfExpr& node);
    DocId print_match(const front::MatchExpr& node);
    DocId print_match_arm(const front::MatchArm& arm);
    DocId print_while(const front::WhileExpr& node);
    DocId print_for(const front::ForExpr& node);
    DocId print_loop(const front::LoopExpr& node);
    DocId print_jump(const front::Expr& expr);
    DocId print_label(std::optional<base::Symbol> label);
    DocId print_condition_head(
        front::TokenKind keyword,
        front::PatternId pattern,
        front::ExprId condition
    );

    DocId print_type(front::TypeId id);
    DocId print_type_list(front::List<front::TypeId> types);
    DocId print_paren_types(front::List<front::TypeId> types);
    DocId print_tuple_type(const front::PathType& node);
    DocId print_tuple_literal(const front::StructLiteralExpr& node);
    DocId print_tuple_pattern(const front::StructPattern& node);
    [[nodiscard]] bool starts_with_paren(base::Span span) const;
    [[nodiscard]] bool is_tuple_literal(const front::Expr& expr) const;
    DocId print_array_type(front::TypeId id);
    DocId print_fn_pointer(const front::FnPtrType& node);

    DocId print_pattern(front::PatternId id);
    DocId print_struct_pattern(const front::StructPattern& node);
    DocId print_variant_pattern(const front::VariantPattern& node);

    template <typename Element> DocId print_list(const ListSpec& spec, Element&& element);

    DocId concat2(DocId first, DocId second);
    DocId space();

    const front::Ast& ast_;
    DocArena& arena_;
    std::string_view text_;
    Cursor cursor_;
    std::vector<front::ExprId> spine_;
    std::vector<front::TypeId> type_spine_;
    std::vector<DocId> link_docs_;
    std::vector<std::uint8_t> link_flags_;
    bool open_chain_ = false;
    DocId header_group_;
    DocId space_;
    DocId comma_;
};

}

#include "print/list.hpp"
