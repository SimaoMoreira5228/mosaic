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
    if (!target_def.item.valid() || info == nullptr || info->is_enum) {
        return false;
    }
    const std::uint32_t unit = target_def.unit;
    front::Ast& ast = asts_[unit];
    const base::Span span = hook.span;
    const front::Item& target_item = package.ast(unit).items[target_def.item];
    const auto* struct_decl = std::get_if<front::StructItem>(&target_item.data);
    if (struct_decl == nullptr) {
        return false;
    }
    const front::List<front::GenericParam> target_generics = struct_decl->generics;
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

    front::FnItem method;
    method.name_span = span;
    std::vector<front::StmtId> body_statements;

    base::Symbol source_name = {};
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
            .name_span = span,
        };
        method.params = ast.params.add(std::span(&param, 1));

        for (const sema::Payload& payload : typed_.adts.fields(*info)) {
            const front::ExprId self_expr = add_expr(front::SelfExpr{});
            const front::ExprId visitor_expr = add_name(visitor_param_name);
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
            const front::ExprId call = add_method_call(
                visitor_expr,
                interner_.intern(call_name),
                {add_string_literal(ast, span, std::string(interner_.resolve(payload.name))),
                 argument}
            );
            body_statements.push_back(add_stmt(front::ExprStmt{.expr = call}));
        }
    } else {
        source_name = interner_.intern("shape_source");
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

        std::vector<base::Symbol> local_names;
        std::size_t index = 0;
        for (const sema::Payload& payload : typed_.adts.fields(*info)) {
            const sema::TypeKind kind = typed_.types.kind(payload.type);
            const std::string_view reader = scalar_reader(kind);
            front::ExprId init{};
            if (!reader.empty()) {
                init = add_method_call(
                    add_name(source_name),
                    interner_.intern(reader),
                    {add_string_literal(ast, span, std::string(interner_.resolve(payload.name)))}
                );
            } else if (kind == sema::TypeKind::Adt) {
                const sema::DefId field_def = typed_.types.adt_def(payload.type);
                const sema::Def& field_data = package.defs[field_def];
                front::ExprId type_expr{};
                if (field_data.module == package.unit_modules[unit]) {
                    type_expr = add_name(field_data.name);
                } else {
                    base::Symbol alias{};
                    bool found_alias = false;
                    for (const auto& [name, binding] : package.unit_imports[unit]) {
                        if (!binding.is_c && binding.id == field_data.module.value) {
                            alias = name;
                            found_alias = true;
                            break;
                        }
                    }
                    if (!found_alias) {
                        diagnostics_.error(
                            meta_type_error,
                            files_[unit],
                            span,
                            std::format(
                                "shape construction needs the target module to import the module "
                                "of field type `{}`",
                                type_name_of(payload.type)
                            )
                        );
                        failed_ = true;
                        return false;
                    }
                    type_expr = add_expr(
                        front::FieldExpr{.base = add_name(alias), .name = field_data.name}
                    );
                }
                const front::ExprId callee = add_expr(
                    front::FieldExpr{
                        .base = type_expr,
                        .name = interner_.intern("read_from"),
                    }
                );
                init = add_expr(
                    front::CallExpr{
                        .callee = callee,
                        .args = ast.expr_lists.add(
                            std::vector<front::ExprId>{
                                add_name(source_name),
                                add_string_literal(
                                    ast,
                                    span,
                                    std::string(interner_.resolve(payload.name))
                                ),
                            }
                        ),
                        .block = {},
                    }
                );
            } else {
                diagnostics_.error(
                    meta_type_error,
                    files_[unit],
                    span,
                    std::format(
                        "shape construction cannot read field `{}` of type `{}` yet",
                        interner_.resolve(payload.name),
                        type_name_of(payload.type)
                    )
                );
                failed_ = true;
                return false;
            }
            const base::Symbol local = interner_.intern(std::format("shape_field_{}", index));
            local_names.push_back(local);
            const front::PatternId pattern = ast.patterns.add(
                front::Pattern{
                    .span = span,
                    .data = front::BindingPattern{
                        .name = local,
                        .is_mut = false,
                        .mode = front::BindingMode::Value,
                        .name_span = span,
                    },
                }
            );
            body_statements.push_back(add_stmt(
                front::LetStmt{
                    .pattern = pattern,
                    .type = {},
                    .init = init,
                    .attrs = {},
                    .is_mut = false,
                }
            ));
            ++index;
        }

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
        body_statements.push_back(add_stmt(front::ExprStmt{.expr = guard}));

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
    changed_ = true;
    return true;
}

} // namespace mosaic::meta
