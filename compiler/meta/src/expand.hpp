#pragma once

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "ast/ast.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/resolve.hpp"
#include "source_map.hpp"
#include "types/core/typed.hpp"

namespace mosaic::meta {

inline constexpr std::size_t max_generator_steps = 20000;
inline constexpr std::size_t max_generator_depth = 128;
inline constexpr std::size_t max_generator_declarations = 256;
inline constexpr std::size_t max_generator_applications = 256;
inline constexpr std::size_t max_generator_string_bytes = 1u << 20;
inline constexpr std::string_view meta_budget_error = "E-META-BUDGET";
inline constexpr std::string_view meta_cycle_error = "E-META-CYCLE";

struct TypeHandle {
    enum class Kind : std::uint8_t {
        Sema,
        Interface,
        Ref,
    };

    Kind kind = Kind::Sema;
    sema::TypeRef type = {};
    sema::DefId def = {};
    bool is_mut = false;
    std::shared_ptr<TypeHandle> inner;
};

using TypeHandlePtr = std::shared_ptr<TypeHandle>;

struct FieldHandle {
    sema::DefId adt = {};
    std::uint32_t field_index = 0;
    bool is_pub = false;
    base::Symbol name = {};
    sema::TypeRef type = {};
    base::Span span = {};
};

struct FunctionHandle {
    sema::DefId def = {};
    base::Symbol name = {};
    std::string c_symbol;
    bool is_public = false;
    bool is_static = false;
    bool is_const = false;
    bool is_unsafe = false;
    bool is_variadic = false;
    bool is_extern_c = false;
    std::uint32_t parameter_count = 0;
};

struct BitfieldHandle {
    base::Symbol name = {};
    std::uint32_t offset = 0;
    std::uint32_t width = 0;
    bool is_signed = false;
    sema::TypeRef type = {};
};

struct ParamHandle {
    std::uint32_t index = 0;
    std::string qualifiers;
    sema::TypeRef type = {};
};

struct CEnumMemberHandle {
    std::string name;
    std::int64_t value = 0;
};

struct CEnumHandle {
    std::string name;
    std::uint32_t size = 0;
    bool is_signed = false;
    std::vector<CEnumMemberHandle> members;
};

struct VariantHandle {
    sema::DefId adt = {};
    std::uint32_t index = 0;
    base::Symbol name = {};
    std::uint32_t payload_first = 0;
    std::uint32_t payload_count = 0;
};

struct AttributeValue {
    base::Symbol name = {};
    std::string text;
    bool has_text = false;
    bool boolean = false;
    bool has_boolean = false;
    std::int64_t integer = 0;
    bool has_integer = false;
};

struct MetadataEntry {
    std::string name;
    std::vector<AttributeValue> values;
    sema::DefId declaration = {};
};

struct ExprSpec {
    enum class Kind : std::uint8_t {
        SelfField,
        ParamField,
        BoolLiteral,
        IntLiteral,
        StringLiteral,
        Binary,
        Return,
        IfNotReturnFalse,
        IfThenReturn,
        ShapeLiteral,
        Param,
    };

    Kind kind = Kind::BoolLiteral;
    base::Symbol symbol = {};
    base::Symbol field = {};
    front::BinaryOp op = front::BinaryOp::Eq;
    std::shared_ptr<ExprSpec> lhs;
    std::shared_ptr<ExprSpec> rhs;
    bool boolean = false;
    std::int64_t integer = 0;
    std::string text;
    std::string fields_text;
};

using ExprSpecPtr = std::shared_ptr<ExprSpec>;

struct MethodSpec {
    base::Symbol name = {};
    front::Receiver receiver = front::Receiver::None;
    struct Parameter {
        base::Symbol name = {};
        TypeHandlePtr type;
    };
    std::vector<Parameter> params;
    TypeHandlePtr ret;
    std::vector<ExprSpecPtr> body;
};

using MethodSpecPtr = std::shared_ptr<MethodSpec>;

struct Value {
    enum class Kind : std::uint8_t {
        None,
        Int,
        Bool,
        String,
        TypeInfo,
        FieldInfo,
        List,
        MethodBuilder,
        BlockBuilder,
        ExprBuilder,
        AttributeInfo,
        VariantInfo,
        FunctionInfo,
        BitfieldInfo,
        CTypeInfo,
        ParamInfo,
        CEnumMemberInfo,
    };

    Kind kind = Kind::None;
    std::int64_t integer = 0;
    bool boolean = false;
    std::string text;
    TypeHandlePtr type;
    FieldHandle field;
    VariantHandle variant;
    FunctionHandle function;
    BitfieldHandle bitfield;
    ParamHandle param;
    std::shared_ptr<CEnumHandle> c_enum;
    std::shared_ptr<CEnumMemberHandle> c_enum_member;
    std::shared_ptr<std::vector<Value>> list;
    MethodSpecPtr method;
    std::shared_ptr<std::vector<ExprSpecPtr>> block;
    ExprSpecPtr expr;
    std::shared_ptr<MetadataEntry> attribute;
};

struct MetadataKey {
    std::uint32_t def = 0;
    std::int32_t field = -1;

    auto operator<=>(const MetadataKey&) const = default;
};

struct GeneratorApplication {
    sema::DefId generator;
    std::uint32_t unit = 0;
    front::ItemId target_item = {};
    base::Span span = {};
    std::vector<sema::DefId> ancestors;
};

struct EmittedImpl {
    sema::DefId target;
    sema::DefId interface;
    MethodSpecPtr method;
    base::Span span;
    sema::DefId generator = {};
    std::uint32_t application_unit = 0;
    base::Span application_span = {};
    std::uint32_t generator_unit = 0;
    base::Span generator_span = {};
};

enum class ShapeHookKind : std::uint8_t {
    Read,
    Mutate,
    Construct,
};

struct ShapeHookRequest {
    sema::DefId target = {};
    ShapeHookKind kind = ShapeHookKind::Read;
    base::Span span = {};
    sema::DefId generator = {};
    std::uint32_t application_unit = 0;
    base::Span application_span = {};
    std::uint32_t generator_unit = 0;
    base::Span generator_span = {};
};

struct GeneratedDeclaration {
    std::uint32_t target_unit = 0;
    sema::DefId target = {};
    sema::DefId generator = {};
    std::string target_name;
    std::string generator_name;
    std::uint32_t application_unit = 0;
    base::Span application_span = {};
    std::uint32_t generator_unit = 0;
    base::Span generator_span = {};
    std::string text;
};

struct DependencyInput {
    std::uint32_t unit = 0;
    base::Span span = {};
};

struct MetaDependency {
    std::uint32_t unit = 0;
    std::string material;
    std::vector<DependencyInput> inputs;
};

struct ExpansionResult {
    bool changed = false;
    std::vector<MetaDependency> dependencies;
    std::vector<GeneratedDeclaration> declarations;
    std::vector<std::uint8_t> modified_units;
};

class Expander {
  public:
    Expander(
        std::vector<front::Ast>& asts,
        const std::vector<base::FileId>& files,
        const sema::Resolved& resolved,
        sema::Typed& typed,
        const base::SourceMap& sources,
        base::Interner& interner,
        base::Diagnostics& diagnostics,
        std::span<const std::uint8_t> preexpanded
    );

    ExpansionResult expand();

  private:
    struct Flow {
        enum class Kind : std::uint8_t {
            Value,
            Return,
            Fail,
        };

        Kind kind = Kind::Fail;
        Value value;
    };

    void scan_attributes();
    bool
    validate_metadata(const front::Item& item, const front::Attr& attr, sema::DefId declaration);
    bool resolve_meta_declaration(
        std::uint32_t unit,
        const front::Attr& attr,
        sema::DefId& declaration,
        bool& is_generator
    ) const;
    bool validate_metadata_arguments(
        const front::Attr& attr,
        sema::DefId declaration,
        std::vector<AttributeValue>& out
    );
    bool execute_generator(const GeneratorApplication& application);
    bool materialize_emitted();
    bool materialize_impl(const EmittedImpl& emitted);
    bool materialize_shape_hook(const ShapeHookRequest& hook);
    [[nodiscard]] std::string source_slice(std::uint32_t unit, base::Span span);
    [[nodiscard]] std::string describe_metadata_entries(std::uint32_t def);
    [[nodiscard]] bool unit_preexpanded(std::uint32_t unit) const;
    [[nodiscard]] std::string
    describe_type_dependency(const TypeHandlePtr& type, std::size_t depth);
    [[nodiscard]] std::string describe_function_dependency(sema::DefId def);
    void budget_error(std::uint32_t unit, base::Span span, std::string message);
    [[nodiscard]] bool reserve_declaration(std::uint32_t unit, base::Span span);
    [[nodiscard]] std::string render_item(std::uint32_t unit, front::ItemId item) const;
    void record_generated(
        std::uint32_t unit,
        sema::DefId target,
        sema::DefId generator,
        std::uint32_t application_unit,
        base::Span application_span,
        std::uint32_t generator_unit,
        base::Span generator_span,
        std::string text
    );
    [[nodiscard]] sema::DefId meta_interface_def(std::string_view name) const;
    [[nodiscard]] TypeHandlePtr meta_interface(std::string_view name) const;

    Flow eval_expr(std::uint32_t unit, front::ExprId id, std::size_t depth);
    Flow eval_block(std::uint32_t unit, const front::BlockExpr& block, std::size_t depth);
    Flow eval_statement(std::uint32_t unit, front::StmtId id, std::size_t depth);
    Flow eval_method_call(
        std::uint32_t unit,
        front::ExprId id,
        const front::MethodCallExpr& call,
        std::size_t depth
    );
    Flow eval_meta_call(
        std::uint32_t unit,
        const front::MethodCallExpr& call,
        const std::vector<Value>& args,
        std::size_t depth
    );
    Flow eval_value_method(
        const Value& receiver,
        const front::MethodCallExpr& call,
        const std::vector<Value>& args
    );
    void bind_pattern(std::uint32_t unit, front::PatternId pattern, const Value& value);

    [[nodiscard]] TypeHandlePtr type_from_ast(std::uint32_t unit, front::TypeId id);
    [[nodiscard]] TypeHandlePtr type_from_ref(sema::TypeRef type) const;
    [[nodiscard]] TypeHandlePtr type_from_def(sema::DefId def);
    [[nodiscard]] bool
    require_interface(const TypeHandlePtr& type, sema::DefId iface, base::Span span);
    [[nodiscard]] std::string type_label(const TypeHandlePtr& type) const;
    [[nodiscard]] std::string type_name_of(sema::TypeRef type) const;
    [[nodiscard]] bool type_satisfies_interface(sema::TypeRef type, sema::DefId iface) const;
    [[nodiscard]] bool primitive_satisfies_interface(sema::TypeKind kind, sema::DefId iface) const;

    [[nodiscard]] front::TypeId materialize_type(
        front::Ast& ast,
        std::uint32_t unit,
        const TypeHandlePtr& type,
        base::Span span
    );
    [[nodiscard]] front::TypeId materialize_ref_type(
        front::Ast& ast,
        std::uint32_t unit,
        const TypeHandlePtr& type,
        base::Span span
    );
    [[nodiscard]] front::ExprId
    materialize_expr(front::Ast& ast, std::uint32_t unit, const ExprSpecPtr& spec, base::Span span);
    [[nodiscard]] front::ExprId materialize_binary(
        front::Ast& ast,
        std::uint32_t unit,
        front::BinaryOp op,
        const ExprSpecPtr& lhs,
        const ExprSpecPtr& rhs,
        base::Span span
    );
    [[nodiscard]] front::ExprId
    add_literal(front::Ast& ast, base::Span span, front::Literal literal);
    [[nodiscard]] front::ExprId
    add_string_literal(front::Ast& ast, base::Span span, const std::string& text);
    [[nodiscard]] front::ExprId add_bool_literal(front::Ast& ast, base::Span span, bool value);
    [[nodiscard]] front::ExprId
    add_block(front::Ast& ast, base::Span span, std::vector<front::ExprId> expressions);
    void append_item(front::Ast& ast, front::ItemId item);

    std::vector<front::Ast>& asts_;
    const std::vector<base::FileId>& files_;
    const sema::Resolved& resolved_;
    sema::Typed& typed_;
    const base::SourceMap& sources_;
    base::Interner& interner_;
    base::Diagnostics& diagnostics_;

    std::vector<GeneratorApplication> applications_;
    std::vector<EmittedImpl> emitted_;
    std::vector<ShapeHookRequest> shape_hooks_;
    std::vector<MetaDependency> dependencies_;
    std::vector<DependencyInput> active_inputs_;
    std::vector<std::uint8_t> preexpanded_;
    std::vector<std::uint8_t> modified_units_;
    std::vector<GeneratedDeclaration> declarations_;
    std::vector<std::string> reflection_log_;
    std::vector<sema::DefId> generator_stack_;
    sema::DefId current_generator_ = {};
    std::uint32_t current_generator_unit_ = 0;
    base::Span current_generator_span_ = {};
    std::string current_generator_name_;
    std::string current_target_name_;
    std::size_t steps_ = 0;
    std::size_t declarations_used_ = 0;
    std::map<MetadataKey, std::vector<MetadataEntry>> metadata_;
    std::unordered_map<std::uint32_t, std::uint8_t> grants_;
    std::unordered_map<std::uint32_t, Value> locals_;
    std::uint32_t current_unit_ = 0;
    front::ItemId current_item_ = {};
    base::Span application_span_ = {};
    std::uint32_t application_unit_ = 0;
    sema::DefId current_target_ = {};
    bool failed_ = false;
    bool changed_ = false;
};

[[nodiscard]] ExpansionResult expand(
    std::vector<front::Ast>& asts,
    const std::vector<base::FileId>& files,
    const sema::Resolved& resolved,
    sema::Typed& typed,
    const base::SourceMap& sources,
    base::Interner& interner,
    base::Diagnostics& diagnostics,
    std::span<const std::uint8_t> preexpanded = {}
);

}
