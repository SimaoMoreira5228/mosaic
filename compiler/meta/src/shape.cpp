#include "expand.hpp"

#include <format>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace mosaic::meta {

namespace {

constexpr std::string_view meta_type_error = "E-META-TYPE";

}

bool Expander::materialize_shape_hook(const ShapeHookRequest& hook) {
    const sema::Package& package = resolved_.package;
    const sema::Def& target_def = package.defs[hook.target];
    const sema::AdtInfo* info = typed_.adts.find(hook.target);
    if (!target_def.item.valid() || info == nullptr) {
        return false;
    }
    const std::uint32_t unit = target_def.unit;
    front::Ast& ast = asts_[unit];
    const base::Span span = hook.span;
    front::List<front::GenericParam> target_generics;
    auto* target_struct = std::get_if<front::StructItem>(&asts_[unit].items[target_def.item].data);
    if (target_struct != nullptr) {
        target_generics = target_struct->generics;
    } else if (
        auto* target_enum = std::get_if<front::EnumItem>(&asts_[unit].items[target_def.item].data)
    ) {
        target_generics = target_enum->generics;
    } else {
        return false;
    }
    const TypeHandlePtr target_type = type_from_def(hook.target);
    if (!target_type) {
        return false;
    }

    const TypeHandlePtr visitor_iface = meta_interface(
        hook.kind == ShapeHookKind::Read
            ? "FieldVisitor"
            : (hook.kind == ShapeHookKind::Mutate ? "FieldMutator" : "FieldSource")
    );
    const TypeHandlePtr readable_iface = meta_interface(
        hook.kind == ShapeHookKind::Read
            ? "FieldReadable"
            : (hook.kind == ShapeHookKind::Mutate ? "FieldMutable" : "ShapeConstructible")
    );
    if (!visitor_iface || !readable_iface) {
        diagnostics_.error(
            meta_type_error,
            files_[unit],
            span,
            "std.meta shape hook interfaces are unavailable"
        );
        failed_ = true;
        return false;
    }
    const front::TypeId visitor_bound = materialize_type(ast, unit, visitor_iface, span);
    const front::TypeId readable_conformance = materialize_type(ast, unit, readable_iface, span);

    const auto add_expr = [&](front::ExprData data) {
        return ast.exprs.add(front::Expr{.span = span, .data = std::move(data)});
    };
    const auto add_name = [&](base::Symbol name) {
        return add_expr(front::NameExpr{.name = name});
    };
    const auto add_path_type = [&](base::Symbol name) {
        const front::List<base::Symbol> segments = ast.symbol_lists.add(std::span(&name, 1));
        return ast.types.add(
            front::Type{.span = span, .data = front::PathType{.segments = segments}}
        );
    };
    const auto add_method_call =
        [&](front::ExprId receiver, base::Symbol method, std::vector<front::ExprId> args) {
            return add_expr(
                front::MethodCallExpr{
                    .receiver = receiver,
                    .name = method,
                    .generics = {},
                    .args = ast.expr_lists.add(args),
                    .block = {},
                }
            );
        };
    const auto add_call = [&](base::Symbol callee, std::vector<front::ExprId> args) {
        return add_expr(
            front::CallExpr{
                .callee = add_name(callee),
                .args = ast.expr_lists.add(args),
                .block = {},
            }
        );
    };
    const auto add_stmt = [&](front::StmtData data) {
        return ast.stmts.add(front::Stmt{.span = span, .data = std::move(data)});
    };
    const auto add_stmt_block = [&](std::vector<front::StmtId> stmts) {
        return add_expr(
            front::BlockExpr{
                .statements = ast.stmt_lists.add(stmts),
                .tail = {},
                .is_unsafe = false,
            }
        );
    };
    const auto add_expr_block = [&](front::ExprId expression) {
        return add_stmt_block({add_stmt(front::ExprStmt{.expr = expression})});
    };
    const auto add_return = [&](front::ExprId value) {
        return add_expr(front::ReturnExpr{.value = value});
    };
    const auto add_binding = [&](base::Symbol name) {
        return ast.patterns.add(
            front::Pattern{
                .span = span,
                .data = front::BindingPattern{
                    .name = name,
                    .is_mut = false,
                    .mode = front::BindingMode::Value,
                    .name_span = span,
                },
            }
        );
    };

    const auto scalar_reader = [](sema::TypeKind kind) -> std::string_view {
        switch (kind) {
        case sema::TypeKind::Bool:
            return "read_bool";
        case sema::TypeKind::I32:
            return "read_i32";
        case sema::TypeKind::I64:
            return "read_i64";
        case sema::TypeKind::U64:
            return "read_u64";
        case sema::TypeKind::F64:
            return "read_f64";
        case sema::TypeKind::StringView:
            return "read_string_view";
        default:
            return {};
        }
    };
    const auto scalar_visitor = [](sema::TypeKind kind) -> std::string_view {
        switch (kind) {
        case sema::TypeKind::Bool:
            return "visit_bool";
        case sema::TypeKind::I32:
            return "visit_i32";
        case sema::TypeKind::I64:
            return "visit_i64";
        case sema::TypeKind::U64:
            return "visit_u64";
        case sema::TypeKind::F64:
            return "visit_f64";
        case sema::TypeKind::StringView:
            return "visit_string_view";
        default:
            return {};
        }
    };
    const auto scalar_mutator = [](sema::TypeKind kind) -> std::string_view {
        switch (kind) {
        case sema::TypeKind::Bool:
            return "mutate_bool";
        case sema::TypeKind::I32:
            return "mutate_i32";
        case sema::TypeKind::I64:
            return "mutate_i64";
        case sema::TypeKind::U64:
            return "mutate_u64";
        case sema::TypeKind::F64:
            return "mutate_f64";
        case sema::TypeKind::StringView:
            return "mutate_string_view";
        default:
            return {};
        }
    };

    const auto field_type_expr = [&](sema::TypeRef type) -> front::ExprId {
        const sema::TypeNode node = typed_.types.node(type);
        if (node.kind == sema::TypeKind::Param) {
            if (node.b >= asts_.size()) {
                return {};
            }
            const front::Ast& owner = asts_[node.b];
            if (node.a >= owner.generic_params.size()) {
                return {};
            }
            const front::List<front::GenericParam> one{.start = node.a, .count = 1};
            return add_name(owner.generic_params[one][0].name);
        }
        if (node.kind != sema::TypeKind::Adt) {
            return {};
        }
        const sema::DefId field_def = typed_.types.adt_def(type);
        const sema::Def& field_data = package.defs[field_def];
        if (field_data.module == package.unit_modules[unit]) {
            return add_name(field_data.name);
        }
        for (const auto& [name, binding] : package.unit_imports[unit]) {
            if (!binding.is_c && binding.id == field_data.module.value) {
                return add_expr(front::FieldExpr{.base = add_name(name), .name = field_data.name});
            }
        }
        diagnostics_.error(
            meta_type_error,
            files_[unit],
            span,
            std::format(
                "shape construction needs the target module to import the module of field type "
                "`{}`",
                type_name_of(type)
            )
        );
        failed_ = true;
        return {};
    };

    const auto make_reader_init = [&](sema::TypeRef field_type,
                                      base::Symbol source_name,
                                      const std::string& label,
                                      const std::string& display_name) -> front::ExprId {
        const sema::TypeKind kind = typed_.types.kind(field_type);
        const std::string_view reader = scalar_reader(kind);
        if (!reader.empty()) {
            return add_method_call(
                add_name(source_name),
                interner_.intern(reader),
                {add_string_literal(ast, span, label)}
            );
        }
        if (kind != sema::TypeKind::Adt && kind != sema::TypeKind::Param) {
            diagnostics_.error(
                meta_type_error,
                files_[unit],
                span,
                std::format(
                    "shape construction cannot read field `{}` of type `{}` yet",
                    display_name,
                    type_name_of(field_type)
                )
            );
            failed_ = true;
            return {};
        }
        const front::ExprId type_expr = field_type_expr(field_type);
        if (!type_expr.valid() || failed_) {
            return {};
        }
        return add_method_call(
            type_expr,
            interner_.intern("read_from"),
            {add_name(source_name), add_string_literal(ast, span, label)}
        );
    };

    const auto append_error_guard = [&](std::vector<front::StmtId>& statements,
                                        base::Symbol source_name) {
        const front::ExprId failed_call =
            add_method_call(add_name(source_name), interner_.intern("has_error"), {});
        const front::ExprId missing = add_name(interner_.intern("None"));
        const front::ExprId missing_block = add_expr_block(add_return(missing));
        const front::ExprId guard = add_expr(
            front::IfExpr{
                .condition = failed_call,
                .pattern = {},
                .then_branch = missing_block,
                .else_branch = {},
            }
        );
        statements.push_back(add_stmt(front::ExprStmt{.expr = guard}));
    };

    const auto append_bound_field = [&](std::vector<front::StmtId>& statements,
                                        base::Symbol source_name,
                                        sema::TypeRef field_type,
                                        const std::string& label,
                                        const std::string& display_name,
                                        std::size_t index) -> base::Symbol {
        const front::ExprId init = make_reader_init(field_type, source_name, label, display_name);
        if (!init.valid()) {
            return {};
        }
        const base::Symbol local = interner_.intern(std::format("shape_field_{}", index));
        statements.push_back(add_stmt(
            front::LetStmt{
                .pattern = add_binding(local),
                .type = {},
                .init = init,
                .attrs = {},
                .is_mut = false,
            }
        ));
        append_error_guard(statements, source_name);
        return local;
    };

    front::FnItem method;
    method.name_span = span;
    std::vector<front::StmtId> body_statements;

    if (hook.kind == ShapeHookKind::Read || hook.kind == ShapeHookKind::Mutate) {
        const bool read = hook.kind == ShapeHookKind::Read;
        method.name = interner_.intern(read ? "visit_fields" : "visit_fields_mut");
        method.receiver = read ? front::Receiver::Ref : front::Receiver::RefMut;
        method.is_static = false;
        const base::Symbol visitor_type_name = interner_.intern("ShapeVisitor");
        const base::Symbol visitor_param_name = interner_.intern("visitor");

        const front::TypeId visitor_type = add_path_type(visitor_type_name);
        const front::TypeId visitor_ref = ast.types.add(
            front::Type{
                .span = span,
                .data = front::RefType{.inner = visitor_type, .is_mut = true},
            }
        );
        const front::GenericParam generic{
            .span = span,
            .name = visitor_type_name,
            .bounds = ast.type_lists.add(std::span(&visitor_bound, 1)),
            .name_span = span,
        };
        method.generics = ast.generic_params.add(std::span(&generic, 1));
        const front::Param param{
            .span = span,
            .name = visitor_param_name,
            .type = visitor_ref,
            .default_value = {},
            .name_span = span,
        };
        method.params = ast.params.add(std::span(&param, 1));

        const auto append_visitor_call = [&](std::vector<front::StmtId>& statements,
                                             std::string_view method_name,
                                             const std::string& label,
                                             front::ExprId value) {
            const front::ExprId call = add_method_call(
                add_name(visitor_param_name),
                interner_.intern(method_name),
                {add_string_literal(ast, span, label), value}
            );
            statements.push_back(add_stmt(front::ExprStmt{.expr = call}));
        };

        if (!info->is_enum) {
            for (const sema::Payload& payload : typed_.adts.fields(*info)) {
                const front::ExprId self_expr = add_expr(front::SelfExpr{});
                const sema::TypeKind kind = typed_.types.kind(payload.type);
                const std::string_view typed_method =
                    read ? scalar_visitor(kind) : scalar_mutator(kind);
                const std::string_view call_name =
                    typed_method.empty() ? (read ? "visit_other" : "mutate_other") : typed_method;
                const front::ExprId field =
                    add_expr(front::FieldExpr{.base = self_expr, .name = payload.name});
                const front::ExprId argument = typed_method.empty()
                    ? add_expr(
                          front::UnaryExpr{
                              .op = read ? front::UnaryOp::AddrOf : front::UnaryOp::AddrOfMut,
                              .operand = field,
                          }
                      )
                    : (read ? field
                            : add_expr(
                                  front::UnaryExpr{
                                      .op = front::UnaryOp::AddrOfMut,
                                      .operand = field,
                                  }
                              ));
                const std::string label = std::string(interner_.resolve(payload.name));
                append_visitor_call(body_statements, call_name, label, argument);
            }
        } else {
            std::vector<front::MatchArm> arms;
            const auto variants = typed_.adts.variants_of(*info);
            for (std::uint32_t variant_index = 0; variant_index < info->count; ++variant_index) {
                const sema::VariantInfo& variant = variants[variant_index];
                const auto payload = typed_.adts.payload(variant);
                const std::string variant_name(interner_.resolve(variant.name));
                std::vector<base::Symbol> segments{
                    target_def.name,
                    variant.name,
                };
                const front::List<base::Symbol> segment_list = ast.symbol_lists.add(segments);
                std::vector<front::StmtId> arm_statements;
                const front::ExprId variant_call = add_method_call(
                    add_name(visitor_param_name),
                    interner_.intern("variant"),
                    {add_string_literal(ast, span, variant_name)}
                );
                arm_statements.push_back(add_stmt(front::ExprStmt{.expr = variant_call}));
                std::vector<base::Symbol> locals;
                locals.reserve(payload.size());
                for (std::size_t index = 0; index < payload.size(); ++index) {
                    const std::string suffix = std::to_string(index);
                    locals.push_back(
                        interner_.intern(std::format("shape_variant_{}_{}", variant_index, index))
                    );
                }
                front::PatternId pattern{};
                if (variant.kind == front::VariantKind::Unit) {
                    pattern = ast.patterns.add(
                        front::Pattern{
                            .span = span,
                            .data = front::PathPattern{.segments = segment_list},
                        }
                    );
                } else if (variant.kind == front::VariantKind::Tuple) {
                    std::vector<front::PatternId> elements;
                    for (const base::Symbol local : locals) {
                        elements.push_back(add_binding(local));
                    }
                    pattern = ast.patterns.add(
                        front::Pattern{
                            .span = span,
                            .data = front::VariantPattern{
                                .segments = segment_list,
                                .elements = ast.pattern_lists.add(elements),
                            },
                        }
                    );
                } else {
                    std::vector<front::FieldPattern> fields;
                    for (std::size_t index = 0; index < payload.size(); ++index) {
                        fields.push_back(
                            front::FieldPattern{
                                .span = span,
                                .name = payload[index].name,
                                .pattern = add_binding(locals[index]),
                                .name_span = span,
                            }
                        );
                    }
                    pattern = ast.patterns.add(
                        front::Pattern{
                            .span = span,
                            .data = front::StructPattern{
                                .segments = segment_list,
                                .fields = ast.field_patterns.add(fields),
                                .has_rest = false,
                            },
                        }
                    );
                }
                for (std::size_t index = 0; index < payload.size(); ++index) {
                    const sema::Payload& field = payload[index];
                    const sema::TypeKind kind = typed_.types.kind(field.type);
                    const std::string_view typed_method =
                        read ? scalar_visitor(kind) : scalar_mutator(kind);
                    const std::string_view call_name = typed_method.empty()
                        ? (read ? "visit_other" : "mutate_other")
                        : typed_method;
                    const std::string field_name = variant.kind == front::VariantKind::Struct
                        ? std::string(interner_.resolve(field.name))
                        : std::to_string(index);
                    const std::string label = variant_name + "." + field_name;
                    front::ExprId argument = add_name(locals[index]);
                    if (read && !typed_method.empty()) {
                        argument = add_expr(
                            front::UnaryExpr{
                                .op = front::UnaryOp::Deref,
                                .operand = argument,
                            }
                        );
                    }
                    append_visitor_call(arm_statements, call_name, label, argument);
                }
                arms.push_back(
                    front::MatchArm{
                        .span = span,
                        .pattern = pattern,
                        .guard = {},
                        .body = add_stmt_block(arm_statements),
                    }
                );
            }
            const front::ExprId scrutinee = add_expr(front::SelfExpr{});
            const front::ExprId matched = add_expr(
                front::MatchExpr{
                    .scrutinee = scrutinee,
                    .arms = ast.match_arms.add(arms),
                }
            );
            body_statements.push_back(add_stmt(front::ExprStmt{.expr = matched}));
        }
    } else {
        const base::Symbol source_name = interner_.intern("shape_source");
        const base::Symbol source_type_name = interner_.intern("ShapeSource");
        method.name = interner_.intern("construct_from");
        method.receiver = front::Receiver::None;
        method.is_static = true;
        const front::TypeId source_type = add_path_type(source_type_name);
        const front::TypeId source_ref = ast.types.add(
            front::Type{
                .span = span,
                .data = front::RefType{.inner = source_type, .is_mut = false},
            }
        );
        const front::GenericParam generic{
            .span = span,
            .name = source_type_name,
            .bounds = ast.type_lists.add(std::span(&visitor_bound, 1)),
            .name_span = span,
        };
        method.generics = ast.generic_params.add(std::span(&generic, 1));
        const front::Param param{
            .span = span,
            .name = source_name,
            .type = source_ref,
            .name_span = span,
        };
        method.params = ast.params.add(std::span(&param, 1));

        const base::Symbol self_name = interner_.intern("Self");
        const base::Symbol option_name = interner_.intern("Option");
        const front::TypeId self_type = add_path_type(self_name);
        const front::TypeId option_type = ast.types.add(
            front::Type{
                .span = span,
                .data = front::PathType{
                    .segments = ast.symbol_lists.add(std::span(&option_name, 1)),
                    .generics = ast.type_lists.add(std::span(&self_type, 1)),
                },
            }
        );
        method.ret = option_type;

        if (!info->is_enum) {
            std::vector<base::Symbol> local_names;
            std::size_t index = 0;
            for (const sema::Payload& payload : typed_.adts.fields(*info)) {
                const std::string field_name(interner_.resolve(payload.name));
                const base::Symbol local = append_bound_field(
                    body_statements,
                    source_name,
                    payload.type,
                    field_name,
                    field_name,
                    index
                );
                if (failed_ || local == base::Symbol{}) {
                    return false;
                }
                local_names.push_back(local);
                ++index;
            }
            if (local_names.empty()) {
                append_error_guard(body_statements, source_name);
            }

            std::vector<front::FieldInit> inits;
            for (const sema::Payload& payload : typed_.adts.fields(*info)) {
                const base::Symbol local = local_names[inits.size()];
                inits.push_back(
                    front::FieldInit{
                        .span = span,
                        .name = payload.name,
                        .value = add_name(local),
                        .name_span = span,
                    }
                );
            }
            const front::ExprId literal = add_expr(
                front::StructLiteralExpr{
                    .path = add_name(target_def.name),
                    .fields = ast.field_inits.add(inits),
                }
            );
            const front::ExprId some = add_call(interner_.intern("Some"), {literal});
            body_statements.push_back(add_stmt(
                front::ExprStmt{
                    .expr = add_return(some),
                }
            ));
        } else {
            const base::Symbol variant_local = interner_.intern("shape_variant");
            const front::ExprId variant_init =
                add_method_call(add_name(source_name), interner_.intern("variant_name"), {});
            body_statements.push_back(add_stmt(
                front::LetStmt{
                    .pattern = add_binding(variant_local),
                    .type = {},
                    .init = variant_init,
                    .attrs = {},
                    .is_mut = false,
                }
            ));
            const auto variants = typed_.adts.variants_of(*info);
            for (std::uint32_t variant_index = 0; variant_index < info->count; ++variant_index) {
                const sema::VariantInfo& variant = variants[variant_index];
                const auto payload = typed_.adts.payload(variant);
                const std::string variant_name(interner_.resolve(variant.name));
                std::vector<front::StmtId> arm_statements;
                std::vector<base::Symbol> locals;
                for (std::size_t index = 0; index < payload.size(); ++index) {
                    const sema::Payload& field = payload[index];
                    const std::string field_name = variant.kind == front::VariantKind::Struct
                        ? std::string(interner_.resolve(field.name))
                        : std::to_string(index);
                    const std::string label = variant_name + "." + field_name;
                    const base::Symbol local = append_bound_field(
                        arm_statements,
                        source_name,
                        field.type,
                        label,
                        label,
                        index
                    );
                    if (failed_ || local == base::Symbol{}) {
                        return false;
                    }
                    locals.push_back(local);
                }
                if (locals.empty()) {
                    append_error_guard(arm_statements, source_name);
                }
                const front::ExprId variant_path = add_expr(
                    front::FieldExpr{
                        .base = add_name(target_def.name),
                        .name = variant.name,
                    }
                );
                front::ExprId constructed{};
                if (variant.kind == front::VariantKind::Unit) {
                    constructed = variant_path;
                } else if (variant.kind == front::VariantKind::Tuple) {
                    std::vector<front::ExprId> args;
                    for (const base::Symbol local : locals) {
                        args.push_back(add_name(local));
                    }
                    constructed = add_method_call(add_name(target_def.name), variant.name, args);
                } else {
                    std::vector<front::FieldInit> inits;
                    for (std::size_t index = 0; index < payload.size(); ++index) {
                        inits.push_back(
                            front::FieldInit{
                                .span = span,
                                .name = payload[index].name,
                                .value = add_name(locals[index]),
                                .name_span = span,
                            }
                        );
                    }
                    constructed = add_expr(
                        front::StructLiteralExpr{
                            .path = variant_path,
                            .fields = ast.field_inits.add(inits),
                        }
                    );
                }
                const front::ExprId some = add_call(interner_.intern("Some"), {constructed});
                arm_statements.push_back(add_stmt(
                    front::ExprStmt{
                        .expr = add_return(some),
                    }
                ));
                const front::ExprId condition = add_expr(
                    front::BinaryExpr{
                        .op = front::BinaryOp::Eq,
                        .lhs = add_name(variant_local),
                        .rhs = add_string_literal(ast, span, variant_name),
                    }
                );
                const front::ExprId branch = add_expr(
                    front::IfExpr{
                        .condition = condition,
                        .pattern = {},
                        .then_branch = add_stmt_block(arm_statements),
                        .else_branch = {},
                    }
                );
                body_statements.push_back(add_stmt(front::ExprStmt{.expr = branch}));
            }
            body_statements.push_back(add_stmt(
                front::ExprStmt{
                    .expr = add_return(add_name(interner_.intern("None"))),
                }
            ));
        }
    }

    method.body = add_stmt_block(body_statements);
    const front::ItemId method_item = ast.items.add(
        front::Item{
            .span = span,
            .attrs = {},
            .is_pub = true,
            .data = method,
        }
    );

    front::ExtendItem extend;
    extend.generics = target_generics;
    extend.target = materialize_type(ast, unit, target_type, span);
    extend.conforms = ast.type_lists.add(std::span(&readable_conformance, 1));
    extend.methods = ast.item_lists.add(std::span(&method_item, 1));
    const front::ItemId extend_item = ast.items.add(
        front::Item{
            .span = span,
            .attrs = {},
            .is_pub = false,
            .data = extend,
        }
    );
    append_item(ast, extend_item);
    modified_units_[unit] = true;
    record_generated(
        unit,
        hook.target,
        hook.generator,
        hook.application_unit,
        hook.application_span,
        hook.generator_unit,
        hook.generator_span,
        render_item(unit, extend_item)
    );
    changed_ = true;
    return true;
}

} // namespace mosaic::meta
