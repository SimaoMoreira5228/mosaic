#include "ast/codec.hpp"

#include <cstdint>
#include <string_view>
#include <type_traits>
#include <variant>

#include "ast/codec/io.hpp"

namespace mosaic::front {

namespace {

using codec::Writer;

void write_span(Writer& out, base::Span span) {
    out.span(span);
}

template <typename Tag> void write_id_list(Writer& out, const std::vector<front::Id<Tag>>& values) {
    out.u32(static_cast<std::uint32_t>(values.size()));
    for (const front::Id<Tag> value : values) {
        out.id(value);
    }
}

void write_literal(Writer& out, const base::Interner& interner, const Literal& literal) {
    out.u8(static_cast<std::uint8_t>(literal.kind));
    out.u8(static_cast<std::uint8_t>(literal.suffix));
    out.symbol(interner, literal.text);
    out.u32(literal.low);
    out.u32(literal.high);
}

void write_attr(Writer& out, const base::Interner& interner, const Attr& attr) {
    write_span(out, attr.span);
    out.symbol(interner, attr.name);
    out.list(attr.path);
    out.list(attr.args);
    out.boolean(attr.has_args);
}

void write_import(Writer& out, const base::Interner& interner, const Import& import) {
    write_span(out, import.span);
    out.boolean(import.is_c);
    out.boolean(import.is_pub);
    out.list(import.path);
    out.optional_symbol(interner, import.header);
    out.optional_symbol(interner, import.with_source);
    out.optional_symbol(interner, import.module);
    out.optional_symbol(interner, import.alias);
    out.optional_symbol(interner, import.strip_prefix);
}

void write_param(Writer& out, const base::Interner& interner, const Param& param) {
    write_span(out, param.span);
    out.symbol(interner, param.name);
    out.id(param.type);
    out.id(param.default_value);
    write_span(out, param.name_span);
}

void write_generic(Writer& out, const base::Interner& interner, const GenericParam& param) {
    write_span(out, param.span);
    out.symbol(interner, param.name);
    out.list(param.bounds);
    write_span(out, param.name_span);
    out.boolean(param.is_const);
    out.id(param.type);
}

void write_field(Writer& out, const base::Interner& interner, const Field& field) {
    write_span(out, field.span);
    out.symbol(interner, field.name);
    out.id(field.type);
    out.boolean(field.is_pub);
    write_span(out, field.name_span);
    out.list(field.attrs);
}

void write_variant(Writer& out, const base::Interner& interner, const Variant& variant) {
    write_span(out, variant.span);
    out.symbol(interner, variant.name);
    out.u8(static_cast<std::uint8_t>(variant.kind));
    out.list(variant.elements);
    out.list(variant.fields);
    write_span(out, variant.name_span);
    out.list(variant.attrs);
}

void write_field_init(Writer& out, const base::Interner& interner, const FieldInit& field) {
    write_span(out, field.span);
    out.symbol(interner, field.name);
    out.id(field.value);
    write_span(out, field.name_span);
}

void write_field_pattern(Writer& out, const base::Interner& interner, const FieldPattern& field) {
    write_span(out, field.span);
    out.symbol(interner, field.name);
    out.id(field.pattern);
    write_span(out, field.name_span);
}

void write_match_arm(Writer& out, const MatchArm& arm) {
    write_span(out, arm.span);
    out.id(arm.pattern);
    out.id(arm.guard);
    out.id(arm.body);
}

void write_expr_data(Writer& out, const base::Interner& interner, const ExprData& data);

void write_pattern_data(Writer& out, const base::Interner& interner, const PatternData& data) {
    std::visit(
        [&](const auto& node) {
            using Node = std::decay_t<decltype(node)>;
            if constexpr (
                std::is_same_v<Node, WildcardPattern> || std::is_same_v<Node, ErrorPattern>
            ) {
                return;
            } else if constexpr (std::is_same_v<Node, BindingPattern>) {
                out.symbol(interner, node.name);
                out.boolean(node.is_mut);
                out.u8(static_cast<std::uint8_t>(node.mode));
                write_span(out, node.name_span);
            } else if constexpr (std::is_same_v<Node, LiteralPattern>) {
                write_literal(out, interner, node.literal);
                out.boolean(node.negated);
            } else if constexpr (std::is_same_v<Node, PathPattern>) {
                out.list(node.segments);
            } else if constexpr (std::is_same_v<Node, VariantPattern>) {
                out.list(node.segments);
                out.list(node.elements);
            } else if constexpr (std::is_same_v<Node, StructPattern>) {
                out.list(node.segments);
                out.list(node.fields);
                out.boolean(node.has_rest);
            } else if constexpr (std::is_same_v<Node, OrPattern>) {
                out.list(node.alternatives);
            }
        },
        data
    );
}

void write_expr_data(Writer& out, const base::Interner& interner, const ExprData& data) {
    std::visit(
        [&](const auto& node) {
            using Node = std::decay_t<decltype(node)>;
            if constexpr (std::is_same_v<Node, LiteralExpr>) {
                write_literal(out, interner, node.literal);
            } else if constexpr (std::is_same_v<Node, NameExpr>) {
                out.symbol(interner, node.name);
                out.list(node.generics);
            } else if constexpr (
                std::is_same_v<Node, SelfExpr> || std::is_same_v<Node, ErrorExpr>
            ) {
                return;
            } else if constexpr (std::is_same_v<Node, UnaryExpr>) {
                out.u8(static_cast<std::uint8_t>(node.op));
                out.id(node.operand);
            } else if constexpr (std::is_same_v<Node, BinaryExpr>) {
                out.u8(static_cast<std::uint8_t>(node.op));
                out.id(node.lhs);
                out.id(node.rhs);
            } else if constexpr (std::is_same_v<Node, CastExpr>) {
                out.id(node.operand);
                out.id(node.type);
            } else if constexpr (std::is_same_v<Node, CallExpr>) {
                out.id(node.callee);
                out.list(node.args);
                out.id(node.block);
            } else if constexpr (std::is_same_v<Node, MethodCallExpr>) {
                out.id(node.receiver);
                out.symbol(interner, node.name);
                out.list(node.generics);
                out.list(node.args);
                out.id(node.block);
                out.u32(node.name_offset);
            } else if constexpr (std::is_same_v<Node, FieldExpr>) {
                out.id(node.base);
                out.symbol(interner, node.name);
                out.u32(node.name_offset);
            } else if constexpr (std::is_same_v<Node, IndexExpr>) {
                out.id(node.base);
                out.id(node.index);
            } else if constexpr (std::is_same_v<Node, SliceExpr>) {
                out.id(node.base);
                out.id(node.lower);
                out.id(node.upper);
            } else if constexpr (std::is_same_v<Node, StructLiteralExpr>) {
                out.id(node.path);
                out.list(node.fields);
            } else if constexpr (std::is_same_v<Node, TryExpr>) {
                out.id(node.operand);
            } else if constexpr (std::is_same_v<Node, RangeExpr>) {
                out.id(node.lower);
                out.id(node.upper);
            } else if constexpr (std::is_same_v<Node, ArrayExpr>) {
                out.boolean(node.repeat);
                if (node.repeat) {
                    out.id(node.value);
                    out.id(node.count);
                }
                out.list(node.elements);
            } else if constexpr (std::is_same_v<Node, BlockExpr>) {
                out.list(node.statements);
                out.id(node.tail);
                out.boolean(node.is_unsafe);
            } else if constexpr (std::is_same_v<Node, ClosureExpr>) {
                out.list(node.params);
                out.id(node.body);
                out.boolean(node.is_move);
            } else if constexpr (std::is_same_v<Node, IfExpr>) {
                out.id(node.condition);
                out.id(node.pattern);
                out.id(node.then_branch);
                out.id(node.else_branch);
            } else if constexpr (std::is_same_v<Node, MatchExpr>) {
                out.id(node.scrutinee);
                out.list(node.arms);
            } else if constexpr (std::is_same_v<Node, LoopExpr>) {
                out.optional_symbol(interner, node.label);
                out.id(node.body);
            } else if constexpr (std::is_same_v<Node, WhileExpr>) {
                out.optional_symbol(interner, node.label);
                out.id(node.condition);
                out.id(node.pattern);
                out.id(node.body);
            } else if constexpr (std::is_same_v<Node, ForExpr>) {
                out.optional_symbol(interner, node.label);
                out.id(node.pattern);
                out.id(node.iterable);
                out.id(node.body);
            } else if constexpr (std::is_same_v<Node, ReturnExpr>) {
                out.id(node.value);
            } else if constexpr (std::is_same_v<Node, BreakExpr>) {
                out.optional_symbol(interner, node.label);
                out.id(node.value);
            } else if constexpr (std::is_same_v<Node, ContinueExpr>) {
                out.optional_symbol(interner, node.label);
            }
        },
        data
    );
}

void write_type_data(Writer& out, const TypeData& data) {
    std::visit(
        [&](const auto& node) {
            using Node = std::decay_t<decltype(node)>;
            if constexpr (std::is_same_v<Node, PathType>) {
                out.list(node.segments);
                out.list(node.generics);
            } else if constexpr (std::is_same_v<Node, RefType>) {
                out.id(node.inner);
                out.boolean(node.is_mut);
            } else if constexpr (std::is_same_v<Node, RawType>) {
                out.id(node.inner);
            } else if constexpr (std::is_same_v<Node, ArrayType>) {
                out.id(node.element);
                out.id(node.length);
            } else if constexpr (std::is_same_v<Node, FnPtrType>) {
                out.list(node.params);
                out.id(node.ret);
                out.boolean(node.is_bound);
                out.boolean(node.is_once);
            } else if constexpr (std::is_same_v<Node, ErrorType>) {
                return;
            } else if constexpr (std::is_same_v<Node, ConstType>) {
                out.id(node.value);
            }
        },
        data
    );
}

void write_stmt_data(Writer& out, const StmtData& data) {
    std::visit(
        [&](const auto& node) {
            using Node = std::decay_t<decltype(node)>;
            if constexpr (std::is_same_v<Node, LetStmt>) {
                out.id(node.pattern);
                out.id(node.type);
                out.id(node.init);
                out.list(node.attrs);
                out.boolean(node.is_mut);
            } else if constexpr (std::is_same_v<Node, DeferStmt>) {
                out.id(node.body);
                out.boolean(node.on_error);
            } else if constexpr (std::is_same_v<Node, ExprStmt>) {
                out.id(node.expr);
            } else if constexpr (std::is_same_v<Node, ItemStmt>) {
                out.id(node.item);
            }
        },
        data
    );
}

void write_item_data(Writer& out, const base::Interner& interner, const ItemData& data) {
    std::visit(
        [&](const auto& node) {
            using Node = std::decay_t<decltype(node)>;
            if constexpr (std::is_same_v<Node, FnItem>) {
                out.symbol(interner, node.name);
                out.list(node.generics);
                out.u8(static_cast<std::uint8_t>(node.receiver));
                out.list(node.params);
                out.id(node.ret);
                out.id(node.body);
                out.boolean(node.is_static);
                out.boolean(node.is_unsafe);
                out.boolean(node.is_const);
                out.boolean(node.is_extern_c);
                out.boolean(node.is_generator);
                write_span(out, node.name_span);
            } else if constexpr (std::is_same_v<Node, StructItem>) {
                out.symbol(interner, node.name);
                out.list(node.generics);
                out.list(node.conforms);
                out.list(node.fields);
                out.list(node.methods);
                out.boolean(node.is_attribute);
                write_span(out, node.name_span);
            } else if constexpr (std::is_same_v<Node, EnumItem>) {
                out.symbol(interner, node.name);
                out.list(node.generics);
                out.list(node.conforms);
                out.list(node.variants);
                write_span(out, node.name_span);
            } else if constexpr (std::is_same_v<Node, InterfaceItem>) {
                out.symbol(interner, node.name);
                out.list(node.generics);
                out.list(node.bounds);
                out.list(node.methods);
                write_span(out, node.name_span);
            } else if constexpr (std::is_same_v<Node, ExtendItem>) {
                out.list(node.generics);
                out.id(node.target);
                out.list(node.conforms);
                out.list(node.methods);
            } else if constexpr (std::is_same_v<Node, ConstItem>) {
                out.symbol(interner, node.name);
                out.id(node.type);
                out.id(node.value);
                write_span(out, node.name_span);
            } else if constexpr (std::is_same_v<Node, TypeAliasItem>) {
                out.symbol(interner, node.name);
                out.id(node.aliased);
                out.boolean(node.is_distinct);
                write_span(out, node.name_span);
            } else if constexpr (std::is_same_v<Node, TestItem>) {
                out.symbol(interner, node.name);
                out.id(node.body);
                write_span(out, node.name_span);
            } else if constexpr (std::is_same_v<Node, ErrorItem>) {
                return;
            }
        },
        data
    );
}

void write_item(Writer& out, const base::Interner& interner, const Item& item) {
    write_span(out, item.span);
    out.list(item.attrs);
    out.boolean(item.is_pub);
    out.u8(static_cast<std::uint8_t>(item.data.index()));
    write_item_data(out, interner, item.data);
}

}

std::string encode_ast(const Ast& ast, const base::Interner& interner) {
    Writer out;
    out.bytes("MOSAST4\n");

    out.vector(ast.exprs.storage(), [&](const Expr& expr) {
        write_span(out, expr.span);
        out.u8(static_cast<std::uint8_t>(expr.data.index()));
        write_expr_data(out, interner, expr.data);
    });

    out.vector(ast.stmts.storage(), [&](const Stmt& stmt) {
        write_span(out, stmt.span);
        out.u8(static_cast<std::uint8_t>(stmt.data.index()));
        write_stmt_data(out, stmt.data);
    });

    out.vector(ast.types.storage(), [&](const Type& type) {
        write_span(out, type.span);
        out.u8(static_cast<std::uint8_t>(type.data.index()));
        write_type_data(out, type.data);
    });

    out.vector(ast.patterns.storage(), [&](const Pattern& pattern) {
        write_span(out, pattern.span);
        out.u8(static_cast<std::uint8_t>(pattern.data.index()));
        write_pattern_data(out, interner, pattern.data);
    });

    out.vector(ast.items.storage(), [&](const Item& item) {
        write_item(out, interner, item);
    });

    write_id_list(out, ast.expr_lists.storage());
    write_id_list(out, ast.stmt_lists.storage());
    write_id_list(out, ast.type_lists.storage());
    write_id_list(out, ast.pattern_lists.storage());
    write_id_list(out, ast.item_lists.storage());

    out.u32(static_cast<std::uint32_t>(ast.symbol_lists.storage().size()));
    for (const base::Symbol symbol : ast.symbol_lists.storage()) {
        out.symbol(interner, symbol);
    }

    out.vector(ast.params.storage(), [&](const Param& param) {
        write_param(out, interner, param);
    });
    out.vector(ast.generic_params.storage(), [&](const GenericParam& param) {
        write_generic(out, interner, param);
    });
    out.vector(ast.fields.storage(), [&](const Field& field) {
        write_field(out, interner, field);
    });
    out.vector(ast.variants.storage(), [&](const Variant& variant) {
        write_variant(out, interner, variant);
    });
    out.vector(ast.field_inits.storage(), [&](const FieldInit& field) {
        write_field_init(out, interner, field);
    });
    out.vector(ast.field_patterns.storage(), [&](const FieldPattern& field) {
        write_field_pattern(out, interner, field);
    });
    out.vector(ast.match_arms.storage(), [&](const MatchArm& arm) {
        write_match_arm(out, arm);
    });
    out.vector(ast.attrs.storage(), [&](const Attr& attr) {
        write_attr(out, interner, attr);
    });
    out.vector(ast.imports.storage(), [&](const Import& import) {
        write_import(out, interner, import);
    });

    out.bytes(ast.strings.data());

    const Module& module = ast.module;
    write_span(out, module.span);
    out.boolean(module.has_declaration);
    out.list(module.attrs);
    out.list(module.post_attrs);
    out.list(module.path);
    out.list(module.imports);
    out.list(module.items);

    return out.take();
}

}
