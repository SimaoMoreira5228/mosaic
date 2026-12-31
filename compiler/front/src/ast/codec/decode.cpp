#include "ast/codec.hpp"

#include <cstdint>
#include <iterator>
#include <string>
#include <type_traits>
#include <utility>
#include <variant>

#include "ast/codec/io.hpp"

namespace mosaic::front {

namespace {

using codec::Reader;

template <typename Tag> bool read_id(Reader& in, Id<Tag>& id) {
    return in.id(id);
}

bool read_span(Reader& in, base::Span& span) {
    return in.span(span);
}

template <typename T> void append_one(ListPool<T>& pool, const T& value) {
    const T one = value;
    static_cast<void>(pool.add(std::span<const T>(&one, 1)));
}

bool read_literal(Reader& in, base::Interner& interner, Literal& literal) {
    std::uint8_t kind = 0;
    std::uint8_t suffix = 0;
    if (!in.u8(kind) || !in.u8(suffix) || kind > static_cast<std::uint8_t>(LiteralKind::False) ||
        suffix > static_cast<std::uint8_t>(LiteralSuffix::F64)) {
        return false;
    }
    literal.kind = static_cast<LiteralKind>(kind);
    literal.suffix = static_cast<LiteralSuffix>(suffix);
    return in.symbol(interner, literal.text) && in.u32(literal.low) && in.u32(literal.high);
}

bool read_expr_data(Reader& in, base::Interner& interner, ExprData& data) {
    std::uint8_t tag = 0;
    if (!in.u8(tag) || tag > 25U) {
        return false;
    }
    switch (tag) {
    case 0: {
        LiteralExpr node;
        if (!read_literal(in, interner, node.literal)) {
            return false;
        }
        data = node;
        return true;
    }
    case 1: {
        NameExpr node;
        if (!in.symbol(interner, node.name) || !in.list(node.generics)) {
            return false;
        }
        data = node;
        return true;
    }
    case 2:
        data = SelfExpr{};
        return true;
    case 3: {
        UnaryExpr node;
        std::uint8_t op = 0;
        if (!in.u8(op) || op > static_cast<std::uint8_t>(UnaryOp::AddrOfRawMut) ||
            !read_id(in, node.operand)) {
            return false;
        }
        node.op = static_cast<UnaryOp>(op);
        data = node;
        return true;
    }
    case 4: {
        BinaryExpr node;
        std::uint8_t op = 0;
        if (!in.u8(op) || op > static_cast<std::uint8_t>(BinaryOp::ShrAssign) ||
            !read_id(in, node.lhs) || !read_id(in, node.rhs)) {
            return false;
        }
        node.op = static_cast<BinaryOp>(op);
        data = node;
        return true;
    }
    case 5: {
        CastExpr node;
        if (!read_id(in, node.operand) || !read_id(in, node.type)) {
            return false;
        }
        data = node;
        return true;
    }
    case 6: {
        CallExpr node;
        if (!read_id(in, node.callee) || !in.list(node.args) || !read_id(in, node.block)) {
            return false;
        }
        data = node;
        return true;
    }
    case 7: {
        MethodCallExpr node;
        if (!read_id(in, node.receiver) || !in.symbol(interner, node.name) ||
            !in.list(node.generics) || !in.list(node.args) || !read_id(in, node.block) ||
            !in.u32(node.name_offset)) {
            return false;
        }
        data = node;
        return true;
    }
    case 8: {
        FieldExpr node;
        if (!read_id(in, node.base) || !in.symbol(interner, node.name) ||
            !in.u32(node.name_offset)) {
            return false;
        }
        data = node;
        return true;
    }
    case 9: {
        IndexExpr node;
        if (!read_id(in, node.base) || !read_id(in, node.index)) {
            return false;
        }
        data = node;
        return true;
    }
    case 10: {
        SliceExpr node;
        if (!read_id(in, node.base) || !read_id(in, node.lower) || !read_id(in, node.upper)) {
            return false;
        }
        data = node;
        return true;
    }
    case 11: {
        StructLiteralExpr node;
        if (!read_id(in, node.path) || !in.list(node.fields)) {
            return false;
        }
        data = node;
        return true;
    }
    case 12: {
        TryExpr node;
        if (!read_id(in, node.operand)) {
            return false;
        }
        data = node;
        return true;
    }
    case 13: {
        RangeExpr node;
        if (!read_id(in, node.lower) || !read_id(in, node.upper)) {
            return false;
        }
        data = node;
        return true;
    }
    case 14: {
        ArrayExpr node;
        if (!in.boolean(node.repeat) ||
            (node.repeat && (!read_id(in, node.value) || !read_id(in, node.count))) ||
            !in.list(node.elements)) {
            return false;
        }
        data = node;
        return true;
    }
    case 15: {
        BlockExpr node;
        if (!in.list(node.statements) || !read_id(in, node.tail) || !in.boolean(node.is_unsafe)) {
            return false;
        }
        data = node;
        return true;
    }
    case 16: {
        ClosureExpr node;
        if (!in.list(node.params) || !read_id(in, node.body) || !in.boolean(node.is_move)) {
            return false;
        }
        data = node;
        return true;
    }
    case 17: {
        IfExpr node;
        if (!read_id(in, node.condition) || !read_id(in, node.pattern) ||
            !read_id(in, node.then_branch) || !read_id(in, node.else_branch)) {
            return false;
        }
        data = node;
        return true;
    }
    case 18: {
        MatchExpr node;
        if (!read_id(in, node.scrutinee) || !in.list(node.arms)) {
            return false;
        }
        data = node;
        return true;
    }
    case 19: {
        LoopExpr node;
        if (!in.optional_symbol(interner, node.label) || !read_id(in, node.body)) {
            return false;
        }
        data = node;
        return true;
    }
    case 20: {
        WhileExpr node;
        if (!in.optional_symbol(interner, node.label) || !read_id(in, node.condition) ||
            !read_id(in, node.pattern) || !read_id(in, node.body)) {
            return false;
        }
        data = node;
        return true;
    }
    case 21: {
        ForExpr node;
        if (!in.optional_symbol(interner, node.label) || !read_id(in, node.pattern) ||
            !read_id(in, node.iterable) || !read_id(in, node.body)) {
            return false;
        }
        data = node;
        return true;
    }
    case 22: {
        ReturnExpr node;
        if (!read_id(in, node.value)) {
            return false;
        }
        data = node;
        return true;
    }
    case 23: {
        BreakExpr node;
        if (!in.optional_symbol(interner, node.label) || !read_id(in, node.value)) {
            return false;
        }
        data = node;
        return true;
    }
    case 24: {
        ContinueExpr node;
        if (!in.optional_symbol(interner, node.label)) {
            return false;
        }
        data = node;
        return true;
    }
    case 25:
        data = ErrorExpr{};
        return true;
    default:
        return false;
    }
}

bool read_pattern_data(Reader& in, base::Interner& interner, PatternData& data) {
    std::uint8_t tag = 0;
    if (!in.u8(tag) || tag > 7U) {
        return false;
    }
    switch (tag) {
    case 0:
        data = WildcardPattern{};
        return true;
    case 1: {
        BindingPattern node;
        std::uint8_t mode = 0;
        if (!in.symbol(interner, node.name) || !in.boolean(node.is_mut) || !in.u8(mode) ||
            mode > static_cast<std::uint8_t>(BindingMode::RefMut) ||
            !read_span(in, node.name_span)) {
            return false;
        }
        node.mode = static_cast<BindingMode>(mode);
        data = node;
        return true;
    }
    case 2: {
        LiteralPattern node;
        if (!read_literal(in, interner, node.literal) || !in.boolean(node.negated)) {
            return false;
        }
        data = node;
        return true;
    }
    case 3: {
        PathPattern node;
        if (!in.list(node.segments)) {
            return false;
        }
        data = node;
        return true;
    }
    case 4: {
        VariantPattern node;
        if (!in.list(node.segments) || !in.list(node.elements)) {
            return false;
        }
        data = node;
        return true;
    }
    case 5: {
        StructPattern node;
        if (!in.list(node.segments) || !in.list(node.fields) || !in.boolean(node.has_rest)) {
            return false;
        }
        data = node;
        return true;
    }
    case 6: {
        OrPattern node;
        if (!in.list(node.alternatives)) {
            return false;
        }
        data = node;
        return true;
    }
    case 7:
        data = ErrorPattern{};
        return true;
    default:
        return false;
    }
}

bool read_type_data(Reader& in, TypeData& data) {
    std::uint8_t tag = 0;
    if (!in.u8(tag) || tag > 6U) {
        return false;
    }
    switch (tag) {
    case 0: {
        PathType node;
        if (!in.list(node.segments) || !in.list(node.generics)) {
            return false;
        }
        data = node;
        return true;
    }
    case 1: {
        RefType node;
        if (!read_id(in, node.inner) || !in.boolean(node.is_mut)) {
            return false;
        }
        data = node;
        return true;
    }
    case 2: {
        RawType node;
        if (!read_id(in, node.inner)) {
            return false;
        }
        data = node;
        return true;
    }
    case 3: {
        ArrayType node;
        if (!read_id(in, node.element) || !read_id(in, node.length)) {
            return false;
        }
        data = node;
        return true;
    }
    case 4: {
        FnPtrType node;
        if (!in.list(node.params) || !read_id(in, node.ret) || !in.boolean(node.is_bound) ||
            !in.boolean(node.is_once)) {
            return false;
        }
        data = node;
        return true;
    }
    case 5:
        data = ErrorType{};
        return true;
    case 6: {
        ConstType node;
        if (!read_id(in, node.value)) {
            return false;
        }
        data = node;
        return true;
    }
    default:
        return false;
    }
}

bool read_stmt_data(Reader& in, StmtData& data) {
    std::uint8_t tag = 0;
    if (!in.u8(tag) || tag > 3U) {
        return false;
    }
    switch (tag) {
    case 0: {
        LetStmt node;
        if (!read_id(in, node.pattern) || !read_id(in, node.type) || !read_id(in, node.init) ||
            !in.list(node.attrs) || !in.boolean(node.is_mut)) {
            return false;
        }
        data = node;
        return true;
    }
    case 1: {
        DeferStmt node;
        if (!read_id(in, node.body) || !in.boolean(node.on_error)) {
            return false;
        }
        data = node;
        return true;
    }
    case 2: {
        ExprStmt node;
        if (!read_id(in, node.expr)) {
            return false;
        }
        data = node;
        return true;
    }
    case 3: {
        ItemStmt node;
        if (!read_id(in, node.item)) {
            return false;
        }
        data = node;
        return true;
    }
    default:
        return false;
    }
}

bool read_item_data(Reader& in, base::Interner& interner, ItemData& data) {
    std::uint8_t tag = 0;
    if (!in.u8(tag) || tag > 8U) {
        return false;
    }
    switch (tag) {
    case 0: {
        FnItem node;
        std::uint8_t receiver = 0;
        if (!in.symbol(interner, node.name) || !in.list(node.generics) || !in.u8(receiver) ||
            receiver > static_cast<std::uint8_t>(Receiver::RefMut) || !in.list(node.params) ||
            !read_id(in, node.ret) || !read_id(in, node.body) || !in.boolean(node.is_static) ||
            !in.boolean(node.is_unsafe) || !in.boolean(node.is_const) ||
            !in.boolean(node.is_extern_c) || !in.boolean(node.is_generator) ||
            !read_span(in, node.name_span)) {
            return false;
        }
        node.receiver = static_cast<Receiver>(receiver);
        data = node;
        return true;
    }
    case 1: {
        StructItem node;
        if (!in.symbol(interner, node.name) || !in.list(node.generics) || !in.list(node.conforms) ||
            !in.list(node.fields) || !in.list(node.methods) || !in.boolean(node.is_attribute) ||
            !read_span(in, node.name_span)) {
            return false;
        }
        data = node;
        return true;
    }
    case 2: {
        EnumItem node;
        if (!in.symbol(interner, node.name) || !in.list(node.generics) || !in.list(node.conforms) ||
            !in.list(node.variants) || !read_span(in, node.name_span)) {
            return false;
        }
        data = node;
        return true;
    }
    case 3: {
        InterfaceItem node;
        if (!in.symbol(interner, node.name) || !in.list(node.generics) || !in.list(node.bounds) ||
            !in.list(node.methods) || !read_span(in, node.name_span)) {
            return false;
        }
        data = node;
        return true;
    }
    case 4: {
        ExtendItem node;
        if (!in.list(node.generics) || !read_id(in, node.target) || !in.list(node.conforms) ||
            !in.list(node.methods)) {
            return false;
        }
        data = node;
        return true;
    }
    case 5: {
        ConstItem node;
        if (!in.symbol(interner, node.name) || !read_id(in, node.type) ||
            !read_id(in, node.value) || !read_span(in, node.name_span)) {
            return false;
        }
        data = node;
        return true;
    }
    case 6: {
        TypeAliasItem node;
        if (!in.symbol(interner, node.name) || !read_id(in, node.aliased) ||
            !in.boolean(node.is_distinct) || !read_span(in, node.name_span)) {
            return false;
        }
        data = node;
        return true;
    }
    case 7: {
        TestItem node;
        if (!in.symbol(interner, node.name) || !read_id(in, node.body) ||
            !read_span(in, node.name_span)) {
            return false;
        }
        data = node;
        return true;
    }
    case 8:
        data = ErrorItem{};
        return true;
    default:
        return false;
    }
}

bool read_import(Reader& in, base::Interner& interner, Import& import) {
    return read_span(in, import.span) && in.boolean(import.is_c) && in.boolean(import.is_pub) &&
        in.list(import.path) && in.optional_symbol(interner, import.header) &&
        in.optional_symbol(interner, import.with_source) &&
        in.optional_symbol(interner, import.module) && in.optional_symbol(interner, import.alias) &&
        in.optional_symbol(interner, import.strip_prefix);
}

bool read_attr(Reader& in, base::Interner& interner, Attr& attr) {
    return read_span(in, attr.span) && in.symbol(interner, attr.name) && in.list(attr.path) &&
        in.list(attr.args) && in.boolean(attr.has_args);
}

bool read_param(Reader& in, base::Interner& interner, Param& param) {
    return read_span(in, param.span) && in.symbol(interner, param.name) &&
        read_id(in, param.type) && read_id(in, param.default_value) &&
        read_span(in, param.name_span);
}

bool read_generic(Reader& in, base::Interner& interner, GenericParam& param) {
    return read_span(in, param.span) && in.symbol(interner, param.name) && in.list(param.bounds) &&
        read_span(in, param.name_span) && in.boolean(param.is_const) && read_id(in, param.type);
}

bool read_field(Reader& in, base::Interner& interner, Field& field) {
    return read_span(in, field.span) && in.symbol(interner, field.name) &&
        read_id(in, field.type) && in.boolean(field.is_pub) && read_span(in, field.name_span) &&
        in.list(field.attrs);
}

bool read_variant(Reader& in, base::Interner& interner, Variant& variant) {
    std::uint8_t kind = 0;
    if (!read_span(in, variant.span) || !in.symbol(interner, variant.name) || !in.u8(kind) ||
        kind > static_cast<std::uint8_t>(VariantKind::Struct) || !in.list(variant.elements) ||
        !in.list(variant.fields) || !read_span(in, variant.name_span) || !in.list(variant.attrs)) {
        return false;
    }
    variant.kind = static_cast<VariantKind>(kind);
    return true;
}

bool read_field_init(Reader& in, base::Interner& interner, FieldInit& field) {
    return read_span(in, field.span) && in.symbol(interner, field.name) &&
        read_id(in, field.value) && read_span(in, field.name_span);
}

bool read_field_pattern(Reader& in, base::Interner& interner, FieldPattern& field) {
    return read_span(in, field.span) && in.symbol(interner, field.name) &&
        read_id(in, field.pattern) && read_span(in, field.name_span);
}

bool read_match_arm(Reader& in, MatchArm& arm) {
    return read_span(in, arm.span) && read_id(in, arm.pattern) && read_id(in, arm.guard) &&
        read_id(in, arm.body);
}

}

bool decode_ast(std::string_view bytes, base::Interner& interner, Ast& out) {
    Reader in(bytes);
    std::string magic;
    if (!in.bytes(magic) || magic != "MOSAST4\n") {
        return false;
    }

    Ast ast;

    std::uint32_t count = 0;
    if (!in.count(count)) {
        return false;
    }
    for (std::uint32_t i = 0; i < count; ++i) {
        Expr expr;
        if (!read_span(in, expr.span) || !read_expr_data(in, interner, expr.data)) {
            return false;
        }
        static_cast<void>(ast.exprs.add(std::move(expr)));
    }

    if (!in.count(count)) {
        return false;
    }
    for (std::uint32_t i = 0; i < count; ++i) {
        Stmt stmt;
        if (!read_span(in, stmt.span) || !read_stmt_data(in, stmt.data)) {
            return false;
        }
        static_cast<void>(ast.stmts.add(std::move(stmt)));
    }

    if (!in.count(count)) {
        return false;
    }
    for (std::uint32_t i = 0; i < count; ++i) {
        Type type;
        if (!read_span(in, type.span) || !read_type_data(in, type.data)) {
            return false;
        }
        static_cast<void>(ast.types.add(std::move(type)));
    }

    if (!in.count(count)) {
        return false;
    }
    for (std::uint32_t i = 0; i < count; ++i) {
        Pattern pattern;
        if (!read_span(in, pattern.span) || !read_pattern_data(in, interner, pattern.data)) {
            return false;
        }
        static_cast<void>(ast.patterns.add(std::move(pattern)));
    }

    if (!in.count(count)) {
        return false;
    }
    for (std::uint32_t i = 0; i < count; ++i) {
        Item item;
        if (!read_span(in, item.span) || !in.list(item.attrs) || !in.boolean(item.is_pub) ||
            !read_item_data(in, interner, item.data)) {
            return false;
        }
        static_cast<void>(ast.items.add(std::move(item)));
    }

    const auto read_ids = [&](auto& pool) -> bool {
        std::uint32_t size = 0;
        if (!in.count(size)) {
            return false;
        }
        for (std::uint32_t i = 0; i < size; ++i) {
            using Id = std::iter_value_t<decltype(pool.storage().begin())>;
            Id value{};
            if (!in.id(value)) {
                return false;
            }
            append_one(pool, value);
        }
        return true;
    };
    if (!read_ids(ast.expr_lists) || !read_ids(ast.stmt_lists) || !read_ids(ast.type_lists) ||
        !read_ids(ast.pattern_lists) || !read_ids(ast.item_lists)) {
        return false;
    }

    if (!in.count(count)) {
        return false;
    }
    for (std::uint32_t i = 0; i < count; ++i) {
        base::Symbol symbol;
        if (!in.symbol(interner, symbol)) {
            return false;
        }
        append_one(ast.symbol_lists, symbol);
    }

    std::vector<Param> params;
    std::vector<GenericParam> generics;
    std::vector<Field> fields;
    std::vector<Variant> variants;
    std::vector<FieldInit> fields_init;
    std::vector<FieldPattern> fields_pattern;
    std::vector<MatchArm> arms;
    std::vector<Attr> attrs;
    std::vector<Import> imports;

    if (!in.vector(
            params,
            [&](Param& value) {
                return read_param(in, interner, value);
            }
        ) ||
        !in.vector(
            generics,
            [&](GenericParam& value) {
                return read_generic(in, interner, value);
            }
        ) ||
        !in.vector(
            fields,
            [&](Field& value) {
                return read_field(in, interner, value);
            }
        ) ||
        !in.vector(
            variants,
            [&](Variant& value) {
                return read_variant(in, interner, value);
            }
        ) ||
        !in.vector(
            fields_init,
            [&](FieldInit& value) {
                return read_field_init(in, interner, value);
            }
        ) ||
        !in.vector(
            fields_pattern,
            [&](FieldPattern& value) {
                return read_field_pattern(in, interner, value);
            }
        ) ||
        !in.vector(
            arms,
            [&](MatchArm& value) {
                return read_match_arm(in, value);
            }
        ) ||
        !in.vector(
            attrs,
            [&](Attr& value) {
                return read_attr(in, interner, value);
            }
        ) ||
        !in.vector(imports, [&](Import& value) {
            return read_import(in, interner, value);
        })) {
        return false;
    }

    for (const Param& value : params) {
        append_one(ast.params, value);
    }
    for (const GenericParam& value : generics) {
        append_one(ast.generic_params, value);
    }
    for (const Field& value : fields) {
        append_one(ast.fields, value);
    }
    for (const Variant& value : variants) {
        append_one(ast.variants, value);
    }
    for (const FieldInit& value : fields_init) {
        append_one(ast.field_inits, value);
    }
    for (const FieldPattern& value : fields_pattern) {
        append_one(ast.field_patterns, value);
    }
    for (const MatchArm& value : arms) {
        append_one(ast.match_arms, value);
    }
    for (const Attr& value : attrs) {
        append_one(ast.attrs, value);
    }
    for (const Import& value : imports) {
        append_one(ast.imports, value);
    }

    std::string strings;
    if (!in.bytes(strings)) {
        return false;
    }
    ast.strings.buffer() = std::move(strings);

    if (!read_span(in, ast.module.span) || !in.boolean(ast.module.has_declaration) ||
        !in.list(ast.module.attrs) || !in.list(ast.module.post_attrs) ||
        !in.list(ast.module.path) || !in.list(ast.module.imports) || !in.list(ast.module.items)) {
        return false;
    }

    if (!in.done()) {
        return false;
    }
    out = std::move(ast);
    return true;
}

}
