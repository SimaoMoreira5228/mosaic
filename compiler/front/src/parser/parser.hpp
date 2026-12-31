#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ast/ast.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "lexer/token.hpp"
#include "parser/scratch.hpp"
#include "span.hpp"

namespace mosaic::front {

inline constexpr std::size_t max_nesting_depth = 256;

namespace parse_error {

inline constexpr std::string_view expected = "E-PARSE-EXPECTED";
inline constexpr std::string_view expression = "E-PARSE-EXPR";
inline constexpr std::string_view type = "E-PARSE-TYPE";
inline constexpr std::string_view pattern = "E-PARSE-PATTERN";
inline constexpr std::string_view item = "E-PARSE-ITEM";
inline constexpr std::string_view receiver = "E-PARSE-RECEIVER";
inline constexpr std::string_view let_initializer = "E-PARSE-LET-INIT";
inline constexpr std::string_view depth = "E-PARSE-DEPTH";
inline constexpr std::string_view integer_overflow = "E-PARSE-INT-OVERFLOW";
inline constexpr std::string_view float_range = "E-PARSE-FLOAT-RANGE";
inline constexpr std::string_view float_suffix = "E-PARSE-FLOAT-SUFFIX";
inline constexpr std::string_view lifetime_reserved = "E-PARSE-LIFETIME-RESERVED";

}

[[nodiscard]] std::optional<LiteralKind> literal_kind(TokenKind kind);

[[nodiscard]] Ast parse(
    base::FileId file,
    std::string_view text,
    base::Interner& interner,
    base::Diagnostics& diagnostics
);

class Parser {
  public:
    Parser(
        base::FileId file,
        std::string_view text,
        base::Interner& interner,
        base::Diagnostics& diagnostics,
        Ast& ast
    );

    void parse_module();

  private:
    class NestingGuard;
    class StructLiteralScope;

    struct Buffers {
        std::vector<ExprId> exprs;
        std::vector<StmtId> stmts;
        std::vector<TypeId> types;
        std::vector<PatternId> patterns;
        std::vector<ItemId> items;
        std::vector<base::Symbol> symbols;
        std::vector<Param> params;
        std::vector<GenericParam> generics;
        std::vector<Field> fields;
        std::vector<Variant> variants;
        std::vector<FieldInit> field_inits;
        std::vector<FieldPattern> field_patterns;
        std::vector<MatchArm> arms;
        std::vector<Attr> attrs;
        std::vector<Import> imports;
    };

    struct ItemHeader {
        std::uint32_t start = 0;
        List<Attr> attrs;
        bool is_pub = false;
    };

    [[nodiscard]] const Token& peek(std::size_t ahead = 0) const;
    [[nodiscard]] TokenKind kind_at(std::size_t ahead = 0) const;
    [[nodiscard]] bool at(TokenKind kind) const;
    [[nodiscard]] bool at_identifier(std::string_view text, std::size_t ahead = 0) const;
    [[nodiscard]] std::string_view text_of(const Token& token) const;
    [[nodiscard]] base::Symbol symbol_of(const Token& token);
    [[nodiscard]] std::uint32_t start_offset() const;
    [[nodiscard]] base::Span span_from(std::uint32_t start) const;

    Token advance();
    bool eat(TokenKind kind);
    bool expect(TokenKind kind);
    base::Symbol expect_identifier();
    bool eat_closing_angle();
    bool eat_amp();
    void split_current(TokenKind remainder);

    void error(std::string_view code, base::Span span, std::string message);
    void error_expected(std::string_view code, std::string_view what);
    void skip_statement();
    void skip_item();
    void skip_member();
    bool enter_nesting();
    void leave_nesting();
    [[nodiscard]] bool at_item_start() const;
    [[nodiscard]] bool at_item_boundary() const;
    [[nodiscard]] bool at_statement_start() const;
    [[nodiscard]] bool at_nested_item_start() const;
    [[nodiscard]] bool at_line_start() const;
    [[nodiscard]] bool at_block_boundary() const;

    ExprId add_expr(std::uint32_t start, ExprData data);
    TypeId add_type(std::uint32_t start, TypeData data);
    PatternId add_pattern(std::uint32_t start, PatternData data);
    StmtId add_stmt(std::uint32_t start, StmtData data);
    ExprId error_expr(std::uint32_t start);
    TypeId error_type(std::uint32_t start);
    PatternId error_pattern(std::uint32_t start);
    [[nodiscard]] bool is_block_like(ExprId id) const;

    void parse_module_declaration();
    List<Attr> parse_module_attrs();
    [[nodiscard]] bool at_module_attr() const;
    Import parse_import();
    List<base::Symbol> parse_path();

    ItemId parse_item();
    ItemHeader parse_item_header();
    List<Attr> parse_attrs();
    ItemData parse_struct();
    ItemData parse_attribute();
    ItemData parse_generator();
    ItemData parse_enum();
    ItemData parse_interface();
    ItemData parse_extend();
    ItemData parse_const();
    ItemData parse_type_alias(bool is_distinct);
    ItemData parse_test();
    List<ItemId> parse_method_list();
    ItemId add_item(const ItemHeader& header, ItemData data);
    [[nodiscard]] bool at_fn_start() const;
    [[nodiscard]] bool at_field_start() const;
    Field parse_field(const ItemHeader& header);
    Variant parse_variant(List<Attr> attrs);
    List<TypeId> parse_conformance();

    ItemData parse_fn();
    List<GenericParam> parse_generic_params();
    List<Param> parse_params(Receiver& receiver);
    bool parse_receiver(Receiver& receiver);

    TypeId parse_type();
    TypeId parse_type_atom();
    TypeId parse_path_type();
    TypeId parse_fn_pointer_type();
    TypeId parse_tuple_type();
    bool reject_lifetime();
    List<TypeId> parse_generic_args();
    [[nodiscard]] bool starts_const_arg() const;
    bool stop_at_greater_ = false;
    List<TypeId> parse_bounds();

    PatternId parse_pattern();
    PatternId parse_pattern_atom();
    PatternId parse_path_pattern();
    PatternId parse_binding_pattern();
    PatternId parse_reference_pattern();
    PatternId parse_literal_pattern();
    PatternId parse_tuple_pattern();
    List<FieldPattern> parse_field_patterns(bool& has_rest);
    List<PatternId> parse_pattern_elements();

    ExprId parse_expr();
    ExprId parse_condition_expr();
    ExprId parse_expr_with(int min_precedence);
    ExprId parse_prefix();
    ExprId parse_postfix(ExprId base, std::uint32_t start);
    ExprId parse_primary();
    ExprId parse_call(ExprId callee, std::uint32_t start);
    ExprId parse_member(ExprId receiver, std::uint32_t start);
    ExprId parse_parenthesized();
    ExprId parse_tuple_rest(ExprId first, std::uint32_t start);
    ExprId parse_tuple_field(ExprId receiver, std::uint32_t start);
    [[nodiscard]] base::Symbol tuple_symbol(std::size_t arity);
    ExprId parse_index_or_slice(ExprId base, std::uint32_t start);
    ExprId parse_struct_literal(ExprId path, std::uint32_t start);
    ExprId parse_array();
    ExprId parse_name();
    ExprId parse_range_prefix();
    ExprId parse_trailing_block();
    List<ExprId> parse_call_args();
    Literal parse_literal();
    void decode_integer_literal(const Token& token, Literal& literal);
    void decode_float_literal(const Token& token, Literal& literal);
    void decode_string_literal(const Token& token, Literal& literal);
    void decode_c_string_literal(const Token& token, Literal& literal);
    [[nodiscard]] bool at_generic_arguments() const;
    [[nodiscard]] bool at_block_parameters() const;
    [[nodiscard]] bool at_expression_start() const;
    [[nodiscard]] bool at_block_like_start() const;
    [[nodiscard]] bool is_path_expr(ExprId id) const;

    ExprId parse_if();
    ExprId parse_match();
    ExprId parse_while(std::optional<base::Symbol> label, std::uint32_t start);
    ExprId parse_loop(std::optional<base::Symbol> label, std::uint32_t start);
    ExprId parse_for(std::optional<base::Symbol> label, std::uint32_t start);
    ExprId parse_labeled();
    ExprId parse_return();
    ExprId parse_break();
    ExprId parse_continue();
    MatchArm parse_match_arm();

    ExprId parse_block(bool is_unsafe = false);
    ExprId parse_block_body(std::uint32_t start, bool is_unsafe);
    StmtId parse_statement(ExprId& tail);
    StmtId parse_let();
    StmtId parse_defer();
    std::optional<base::Symbol> parse_optional_label();

    base::FileId file_;
    std::string_view text_;
    base::Interner& interner_;
    base::Diagnostics& diagnostics_;
    Ast& ast_;
    std::vector<Token> tokens_;
    std::size_t pos_ = 0;
    std::uint32_t previous_end_ = 0;
    std::size_t depth_ = 0;
    bool aborted_ = false;
    bool allow_struct_literal_ = true;
    std::optional<std::uint32_t> last_error_start_;
    base::Symbol error_symbol_;
    Buffers buffers_;
};

class Parser::NestingGuard {
  public:
    explicit NestingGuard(Parser& parser) : parser_(parser), ok_(parser.enter_nesting()) {
    }

    NestingGuard(const NestingGuard&) = delete;
    NestingGuard& operator=(const NestingGuard&) = delete;

    ~NestingGuard() {
        parser_.leave_nesting();
    }

    [[nodiscard]] bool ok() const {
        return ok_;
    }

  private:
    Parser& parser_;
    bool ok_;
};

class Parser::StructLiteralScope {
  public:
    StructLiteralScope(Parser& parser, bool allowed) :
        parser_(parser), saved_(parser.allow_struct_literal_) {
        parser.allow_struct_literal_ = allowed;
    }

    StructLiteralScope(const StructLiteralScope&) = delete;
    StructLiteralScope& operator=(const StructLiteralScope&) = delete;

    ~StructLiteralScope() {
        parser_.allow_struct_literal_ = saved_;
    }

  private:
    Parser& parser_;
    bool saved_;
};

}
