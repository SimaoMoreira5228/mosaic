#include "expand.hpp"

#include <algorithm>
#include <format>
#include <ranges>
#include <span>
#include <string>
#include <variant>

#include "def/builtin.hpp"
#include "types/adt/variant.hpp"

namespace mosaic::meta {

namespace {

constexpr std::string_view meta_type_error = "E-META-TYPE";

} // namespace

front::ExprId Expander::add_literal(front::Ast& ast, base::Span span, front::Literal literal) {
    return ast.exprs.add(front::Expr{.span = span, .data = front::LiteralExpr{.literal = literal}});
}

front::ExprId Expander::add_bool_literal(front::Ast& ast, base::Span span, bool value) {
    front::Literal literal;
    literal.kind = value ? front::LiteralKind::True : front::LiteralKind::False;
    literal.text = interner_.intern(value ? "true" : "false");
    return add_literal(ast, span, literal);
}

front::ExprId
Expander::add_string_literal(front::Ast& ast, base::Span span, const std::string& text) {
    const std::size_t mark = ast.strings.size();
    ast.strings.buffer() += text;
    const front::ByteRange range = ast.strings.since(mark);
    front::Literal literal;
    literal.kind = front::LiteralKind::String;
    literal.text = interner_.intern(text);
    literal.low = range.start;
    literal.high = range.count;
    return add_literal(ast, span, literal);
}

front::ExprId
Expander::add_block(front::Ast& ast, base::Span span, std::vector<front::ExprId> expressions) {
    std::vector<front::StmtId> statements;
    statements.reserve(expressions.size());
    for (const front::ExprId expression : expressions) {
        statements.push_back(ast.stmts.add(
            front::Stmt{
                .span = span,
                .data = front::ExprStmt{.expr = expression},
            }
        ));
    }
    const front::List<front::StmtId> list = ast.stmt_lists.add(statements);
    return ast.exprs.add(
        front::Expr{.span = span, .data = front::BlockExpr{.statements = list, .tail = {}}}
    );
}

void Expander::append_item(front::Ast& ast, front::ItemId item) {
    std::vector<front::ItemId> items;
    for (const front::ItemId existing : ast.item_lists[ast.module.items]) {
        items.push_back(existing);
    }
    items.push_back(item);
    ast.module.items = ast.item_lists.add(items);
}

front::TypeId Expander::materialize_ref_type(
    front::Ast& ast,
    std::uint32_t unit,
    const TypeHandlePtr& type,
    base::Span span
) {
    const front::TypeId inner = materialize_type(ast, unit, type, span);
    return ast.types.add(
        front::Type{.span = span, .data = front::RefType{.inner = inner, .is_mut = false}}
    );
}

front::TypeId Expander::materialize_type(
    front::Ast& ast,
    std::uint32_t unit,
    const TypeHandlePtr& type,
    base::Span span
) {
    if (!type) {
        return {};
    }
    if (type->kind == TypeHandle::Kind::Ref) {
        const front::TypeId inner = materialize_type(ast, unit, type->inner, span);
        return ast.types.add(
            front::Type{
                .span = span,
                .data = front::RefType{.inner = inner, .is_mut = type->is_mut}
            }
        );
    }
    if (type->kind == TypeHandle::Kind::Interface) {
        const sema::Def& interface_def = resolved_.package.defs[type->def];
        std::vector<base::Symbol> path{interface_def.name};
        if (interface_def.kind != sema::DefKind::Builtin &&
            interface_def.module != resolved_.package.unit_modules[unit]) {
            for (const auto& [alias, binding] : resolved_.package.unit_imports[unit]) {
                if (!binding.is_c && binding.id == interface_def.module.value) {
                    path.insert(path.begin(), alias);
                    break;
                }
            }
        }
        const front::List<base::Symbol> segments = ast.symbol_lists.add(path);
        return ast.types.add(
            front::Type{.span = span, .data = front::PathType{.segments = segments}}
        );
    }

    const sema::TypeNode node = typed_.types.node(type->type);
    if (sema::is_primitive(node.kind)) {
        const sema::DefId def = typed_.prelude.def_of(node.kind);
        if (def.valid()) {
            const base::Symbol name = resolved_.package.defs[def].name;
            const front::List<base::Symbol> segments = ast.symbol_lists.add(std::span(&name, 1));
            return ast.types.add(
                front::Type{.span = span, .data = front::PathType{.segments = segments}}
            );
        }
    }
    if (node.kind == sema::TypeKind::Param) {
        const sema::Package& package = resolved_.package;
        if (node.b < package.units.size()) {
            const front::Ast& owner_ast = asts_[node.b];
            if (node.a < owner_ast.generic_params.size()) {
                const front::List<front::GenericParam> one{.start = node.a, .count = 1};
                const base::Symbol name = owner_ast.generic_params[one][0].name;
                const front::List<base::Symbol> segments =
                    ast.symbol_lists.add(std::span(&name, 1));
                return ast.types.add(
                    front::Type{.span = span, .data = front::PathType{.segments = segments}}
                );
            }
        }
    }
    if (node.kind == sema::TypeKind::Adt) {
        const sema::DefId def = typed_.types.adt_def(type->type);
        const base::Symbol name = resolved_.package.defs[def].name;
        std::vector<base::Symbol> path{name};
        if (resolved_.package.defs[def].kind != sema::DefKind::Builtin &&
            resolved_.package.defs[def].module != resolved_.package.unit_modules[unit]) {
            for (const auto& [alias, binding] : resolved_.package.unit_imports[unit]) {
                if (!binding.is_c && binding.id == resolved_.package.defs[def].module.value) {
                    path.insert(path.begin(), alias);
                    break;
                }
            }
        }
        std::vector<front::TypeId> args;
        for (const sema::TypeRef arg : typed_.types.args(type->type)) {
            args.push_back(materialize_type(ast, unit, type_from_ref(arg), span));
        }
        const front::List<base::Symbol> segments = ast.symbol_lists.add(path);
        const front::List<front::TypeId> generics = ast.type_lists.add(args);
        return ast.types.add(
            front::Type{
                .span = span,
                .data = front::PathType{.segments = segments, .generics = generics},
            }
        );
    }

    diagnostics_.error(
        meta_type_error,
        files_[unit],
        span,
        std::format("generator cannot materialize type `{}` yet", type_label(type))
    );
    failed_ = true;
    return {};
}

front::ExprId Expander::materialize_binary(
    front::Ast& ast,
    std::uint32_t unit,
    front::BinaryOp op,
    const ExprSpecPtr& lhs,
    const ExprSpecPtr& rhs,
    base::Span span
) {
    const front::ExprId left = materialize_expr(ast, unit, lhs, span);
    const front::ExprId right = materialize_expr(ast, unit, rhs, span);
    return ast.exprs.add(
        front::Expr{
            .span = span,
            .data = front::BinaryExpr{.op = op, .lhs = left, .rhs = right},
        }
    );
}

front::ExprId Expander::materialize_expr(
    front::Ast& ast,
    std::uint32_t unit,
    const ExprSpecPtr& spec,
    base::Span span
) {
    if (!spec) {
        return {};
    }
    switch (spec->kind) {
    case ExprSpec::Kind::SelfField: {
        const front::ExprId self =
            ast.exprs.add(front::Expr{.span = span, .data = front::SelfExpr{}});
        return ast.exprs.add(
            front::Expr{
                .span = span,
                .data = front::FieldExpr{.base = self, .name = spec->field},
            }
        );
    }
    case ExprSpec::Kind::ParamField: {
        const front::ExprId base = ast.exprs.add(
            front::Expr{
                .span = span,
                .data = front::NameExpr{.name = spec->symbol},
            }
        );
        return ast.exprs.add(
            front::Expr{
                .span = span,
                .data = front::FieldExpr{.base = base, .name = spec->field},
            }
        );
    }
    case ExprSpec::Kind::Param:
        return ast.exprs.add(
            front::Expr{
                .span = span,
                .data = front::NameExpr{.name = spec->symbol},
            }
        );
    case ExprSpec::Kind::BoolLiteral:
        return add_bool_literal(ast, span, spec->boolean);
    case ExprSpec::Kind::IntLiteral: {
        front::Literal literal;
        literal.kind = front::LiteralKind::Integer;
        literal.text = interner_.intern(std::to_string(spec->integer));
        literal.set_bits(static_cast<std::uint64_t>(spec->integer));
        return add_literal(ast, span, literal);
    }
    case ExprSpec::Kind::StringLiteral:
        return add_string_literal(ast, span, spec->text);
    case ExprSpec::Kind::Binary:
        return materialize_binary(ast, unit, spec->op, spec->lhs, spec->rhs, span);
    case ExprSpec::Kind::Return:
        return ast.exprs.add(
            front::Expr{
                .span = span,
                .data = front::ReturnExpr{
                    .value = materialize_expr(ast, unit, spec->lhs, span),
                },
            }
        );
    case ExprSpec::Kind::IfThenReturn: {
        const front::ExprId condition = materialize_expr(ast, unit, spec->lhs, span);
        const front::ExprId returned = materialize_expr(ast, unit, spec->rhs, span);
        const front::ExprId return_expr = ast.exprs.add(
            front::Expr{
                .span = span,
                .data = front::ReturnExpr{.value = returned},
            }
        );
        const front::ExprId then_block = add_block(ast, span, {return_expr});
        return ast.exprs.add(
            front::Expr{
                .span = span,
                .data = front::IfExpr{
                    .condition = condition,
                    .pattern = {},
                    .then_branch = then_block,
                    .else_branch = {},
                },
            }
        );
    }
    case ExprSpec::Kind::ShapeLiteral: {
        const std::string_view module_path = "std.meta";
        sema::ModuleId meta_module{};
        bool found_meta = false;
        for (std::uint32_t index = 0; index < resolved_.package.modules.size(); ++index) {
            const sema::ModuleId module{index};
            if (interner_.resolve(resolved_.package.modules[module].path) == module_path) {
                meta_module = module;
                found_meta = true;
                break;
            }
        }
        front::ExprId path{};
        const sema::ModuleId owner_module = resolved_.package.unit_modules[unit];
        if (found_meta && owner_module.value == meta_module.value) {
            path = ast.exprs.add(
                front::Expr{
                    .span = span,
                    .data = front::NameExpr{.name = interner_.intern("Shape")},
                }
            );
        } else {
            base::Symbol alias{};
            bool has_alias = false;
            for (const auto& [name, binding] : resolved_.package.unit_imports[unit]) {
                if (found_meta && !binding.is_c && binding.id == meta_module.value) {
                    alias = name;
                    has_alias = true;
                    break;
                }
            }
            if (!has_alias) {
                diagnostics_.error(
                    meta_type_error,
                    files_[unit],
                    span,
                    "generated Shape literal needs the target module to import `std.meta`"
                );
                failed_ = true;
                return {};
            }
            const front::ExprId module = ast.exprs.add(
                front::Expr{
                    .span = span,
                    .data = front::NameExpr{.name = alias},
                }
            );
            path = ast.exprs.add(
                front::Expr{
                    .span = span,
                    .data = front::FieldExpr{.base = module, .name = interner_.intern("Shape")},
                }
            );
        }
        std::vector<front::FieldInit> fields;
        fields.push_back(
            front::FieldInit{
                .span = span,
                .name = interner_.intern("name"),
                .value = add_string_literal(ast, span, spec->text),
                .name_span = span,
            }
        );
        front::Literal count;
        count.kind = front::LiteralKind::Integer;
        count.text = interner_.intern(std::to_string(spec->integer));
        count.set_bits(static_cast<std::uint64_t>(spec->integer));
        fields.push_back(
            front::FieldInit{
                .span = span,
                .name = interner_.intern("field_count"),
                .value = add_literal(ast, span, count),
                .name_span = span,
            }
        );
        fields.push_back(
            front::FieldInit{
                .span = span,
                .name = interner_.intern("fields"),
                .value = add_string_literal(ast, span, spec->fields_text),
                .name_span = span,
            }
        );
        const front::List<front::FieldInit> list = ast.field_inits.add(fields);
        return ast.exprs.add(
            front::Expr{
                .span = span,
                .data = front::StructLiteralExpr{.path = path, .fields = list},
            }
        );
    }
    case ExprSpec::Kind::IfNotReturnFalse: {
        const front::ExprId condition = materialize_expr(ast, unit, spec->lhs, span);
        const front::ExprId not_condition = ast.exprs.add(
            front::Expr{
                .span = span,
                .data = front::UnaryExpr{.op = front::UnaryOp::Not, .operand = condition},
            }
        );
        const front::ExprId return_false = ast.exprs.add(
            front::Expr{
                .span = span,
                .data = front::ReturnExpr{.value = add_bool_literal(ast, span, false)},
            }
        );
        const front::ExprId then_block = add_block(ast, span, {return_false});
        return ast.exprs.add(
            front::Expr{
                .span = span,
                .data = front::IfExpr{
                    .condition = not_condition,
                    .pattern = {},
                    .then_branch = then_block,
                    .else_branch = {},
                },
            }
        );
    }
    }
    return {};
}

bool Expander::materialize_impl(const EmittedImpl& emitted) {
    const sema::Package& package = resolved_.package;
    const sema::Def& target_def = package.defs[emitted.target];
    const sema::Def& interface_def = package.defs[emitted.interface];
    static_cast<void>(interface_def);
    if (!target_def.item.valid() || !emitted.interface.valid()) {
        return false;
    }
    const std::uint32_t unit = target_def.unit;
    front::Ast& ast = asts_[unit];
    const base::Span span = emitted.span;
    const TypeHandlePtr target_type = type_from_def(emitted.target);
    const TypeHandlePtr interface_type = std::make_shared<TypeHandle>(
        TypeHandle{.kind = TypeHandle::Kind::Interface, .def = emitted.interface}
    );
    if (!target_type || !interface_type) {
        return false;
    }

    const front::Item& target_item = resolved_.package.ast(target_def.unit).items[target_def.item];
    front::List<front::GenericParam> target_generics;
    if (const auto* struct_decl = std::get_if<front::StructItem>(&target_item.data)) {
        target_generics = struct_decl->generics;
    } else if (const auto* enum_decl = std::get_if<front::EnumItem>(&target_item.data)) {
        target_generics = enum_decl->generics;
    }

    if (!emitted.method) {
        front::ExtendItem extend;
        extend.generics = target_generics;
        extend.target = materialize_type(ast, unit, target_type, span);
        std::vector<front::TypeId> conforms;
        conforms.push_back(materialize_type(ast, unit, interface_type, span));
        extend.conforms = ast.type_lists.add(conforms);
        extend.methods = {};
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
            emitted.target,
            emitted.generator,
            emitted.application_unit,
            emitted.application_span,
            emitted.generator_unit,
            emitted.generator_span,
            render_item(unit, extend_item)
        );
        changed_ = true;
        return true;
    }

    front::FnItem method;
    method.name = emitted.method->name;
    method.name_span = span;
    method.receiver = emitted.method->receiver;
    method.is_static = method.receiver == front::Receiver::None;
    std::vector<front::Param> params;
    for (const auto& param : emitted.method->params) {
        const front::TypeId type = materialize_type(ast, unit, param.type, span);
        params.push_back(
            front::Param{
                .span = span,
                .name = param.name,
                .type = type,
                .default_value = {},
                .name_span = span,
            }
        );
    }
    method.params = ast.params.add(params);
    if (emitted.method->ret) {
        method.ret = materialize_type(ast, unit, emitted.method->ret, span);
    }

    std::vector<front::ExprId> statements;
    for (const ExprSpecPtr& statement : emitted.method->body) {
        statements.push_back(materialize_expr(ast, unit, statement, span));
    }
    method.body = add_block(ast, span, statements);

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
    std::vector<front::TypeId> conforms;
    conforms.push_back(materialize_type(ast, unit, interface_type, span));
    extend.conforms = ast.type_lists.add(conforms);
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
        emitted.target,
        emitted.generator,
        emitted.application_unit,
        emitted.application_span,
        emitted.generator_unit,
        emitted.generator_span,
        render_item(unit, extend_item)
    );
    changed_ = true;
    return true;
}

bool Expander::materialize_emitted() {
    for (const EmittedImpl& emitted : emitted_) {
        if (!materialize_impl(emitted)) {
            return false;
        }
    }
    return true;
}

} // namespace mosaic::meta
