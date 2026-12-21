#include "expand.hpp"

#include <format>
#include <span>
#include <variant>

namespace mosaic::meta {

namespace {

constexpr std::string_view meta_eval_error = "E-META-EVAL";
constexpr std::string_view meta_type_error = "E-META-TYPE";

Value none_value() {
    return Value{.kind = Value::Kind::None};
}

Value bool_value(bool value) {
    return Value{.kind = Value::Kind::Bool, .boolean = value};
}

}

Expander::Flow Expander::eval_method_call(
    std::uint32_t unit,
    front::ExprId id,
    const front::MethodCallExpr& call,
    std::size_t depth
) {
    const front::Ast& ast = asts_[unit];
    if (const auto* receiver_name = std::get_if<front::NameExpr>(&ast.exprs[call.receiver].data)) {
        const sema::Resolution& resolution = resolved_.units[unit].of(call.receiver);
        if (resolution.kind == sema::ResKind::Module) {
            const std::string_view module_path =
                interner_.resolve(resolved_.package.modules[sema::ModuleId{resolution.id}].path);
            if (module_path == "std.meta") {
                std::vector<Value> args;
                for (const front::ExprId arg : ast.expr_lists[call.args]) {
                    Flow value = eval_expr(unit, arg, depth + 1);
                    if (value.kind != Flow::Kind::Value) {
                        return value;
                    }
                    args.push_back(std::move(value.value));
                }
                return eval_meta_call(unit, call, args, depth + 1);
            }
            diagnostics_.error(
                meta_eval_error,
                files_[unit],
                ast.exprs[id].span,
                std::format(
                    "generator cannot call `{}` on module `{}`",
                    interner_.resolve(call.name),
                    module_path
                )
            );
            failed_ = true;
            return Flow{};
        }
        static_cast<void>(receiver_name);
    }

    Flow receiver = eval_expr(unit, call.receiver, depth + 1);
    if (receiver.kind != Flow::Kind::Value) {
        return receiver;
    }
    std::vector<Value> args;
    for (const front::ExprId arg : ast.expr_lists[call.args]) {
        Flow value = eval_expr(unit, arg, depth + 1);
        if (value.kind != Flow::Kind::Value) {
            return value;
        }
        args.push_back(std::move(value.value));
    }
    return eval_value_method(receiver.value, call, args);
}

Expander::Flow Expander::eval_value_method(
    const Value& receiver,
    const front::MethodCallExpr& call,
    const std::vector<Value>& args
) {
    const std::string_view name = interner_.resolve(call.name);
    const auto require_args = [&](std::size_t count) {
        if (args.size() == count) {
            return true;
        }
        failed_ = true;
        return false;
    };

    if (receiver.kind == Value::Kind::ExprBuilder && receiver.expr) {
        if (name == "then_return") {
            if (!require_args(0)) {
                return Flow{};
            }
            auto spec = std::make_shared<ExprSpec>(*receiver.expr);
            spec->kind = ExprSpec::Kind::IfNotReturnFalse;
            return Flow{
                .kind = Flow::Kind::Value,
                .value = Value{.kind = Value::Kind::ExprBuilder, .expr = spec}
            };
        }
    }

    if (receiver.kind == Value::Kind::BlockBuilder && receiver.block) {
        if (name == "append") {
            if (!require_args(1) || args[0].kind != Value::Kind::ExprBuilder || !args[0].expr) {
                return Flow{};
            }
            receiver.block->push_back(args[0].expr);
            return Flow{.kind = Flow::Kind::Value, .value = receiver};
        }
        failed_ = true;
        return Flow{};
    }

    if (receiver.kind == Value::Kind::MethodBuilder && receiver.method) {
        if (name == "receiver_shared_self") {
            if (!require_args(0)) {
                return Flow{};
            }
            receiver.method->receiver = front::Receiver::Ref;
            return Flow{.kind = Flow::Kind::Value, .value = receiver};
        }
        if (name == "receiver_mut_self") {
            if (!require_args(0)) {
                return Flow{};
            }
            receiver.method->receiver = front::Receiver::RefMut;
            return Flow{.kind = Flow::Kind::Value, .value = receiver};
        }
        if (name == "receiver_value_self") {
            if (!require_args(0)) {
                return Flow{};
            }
            receiver.method->receiver = front::Receiver::Value;
            return Flow{.kind = Flow::Kind::Value, .value = receiver};
        }
        if (name == "parameter") {
            if (!require_args(2) || args[0].kind != Value::Kind::String ||
                args[1].kind != Value::Kind::TypeInfo || !args[1].type) {
                return Flow{};
            }
            receiver.method->params.push_back(
                MethodSpec::Parameter{
                    .name = interner_.intern(args[0].text),
                    .type = args[1].type,
                }
            );
            return Flow{.kind = Flow::Kind::Value, .value = receiver};
        }
        if (name == "returns") {
            if (!require_args(1) || args[0].kind != Value::Kind::TypeInfo || !args[0].type) {
                return Flow{};
            }
            receiver.method->ret = args[0].type;
            return Flow{.kind = Flow::Kind::Value, .value = receiver};
        }
        if (name == "body") {
            if (!require_args(1) || args[0].kind != Value::Kind::BlockBuilder || !args[0].block) {
                return Flow{};
            }
            receiver.method->body = *args[0].block;
            return Flow{.kind = Flow::Kind::Value, .value = receiver};
        }
        failed_ = true;
        return Flow{};
    }

    if (receiver.kind == Value::Kind::TypeInfo && receiver.type) {
        if (name == "is_eq" || name == "is_copy") {
            if (!require_args(0)) {
                return Flow{};
            }
            const std::string_view interface_name = name == "is_eq" ? "Eq" : "Copy";
            const base::Symbol symbol = interner_.intern(interface_name);
            const sema::DefId iface = resolved_.package.builtins.find(symbol);
            bool ok = false;
            if (iface.valid() && receiver.type->kind == TypeHandle::Kind::Sema) {
                ok = type_satisfies_interface(receiver.type->type, iface);
            }
            return Flow{.kind = Flow::Kind::Value, .value = bool_value(ok)};
        }
        failed_ = true;
        return Flow{};
    }

    failed_ = true;
    return Flow{};
}

Expander::Flow Expander::eval_meta_call(
    std::uint32_t unit,
    const front::MethodCallExpr& call,
    const std::vector<Value>& args,
    std::size_t depth
) {
    static_cast<void>(depth);
    const front::Ast& ast = asts_[unit];
    const std::string_view name = interner_.resolve(call.name);
    const auto error = [&](std::string message) -> Flow {
        diagnostics_.error(
            meta_eval_error,
            files_[unit],
            ast.exprs[call.receiver].span,
            std::move(message)
        );
        failed_ = true;
        return Flow{};
    };

    if (name == "generator_info") {
        if (args.size() != 1 || args[0].kind != Value::Kind::String) {
            return error("meta.generator expects a generator name");
        }
        const base::Symbol wanted = interner_.intern(args[0].text);
        const sema::Package& package = resolved_.package;
        for (std::uint32_t index = 0; index < package.defs.size(); ++index) {
            const sema::DefId def{index};
            const sema::Def& data = package.defs[def];
            if (data.kind != sema::DefKind::Fn || data.name != wanted || !data.item.valid()) {
                continue;
            }
            const front::Item& item = package.ast(data.unit).items[data.item];
            const auto* fn = std::get_if<front::FnItem>(&item.data);
            if (fn == nullptr || !fn->is_generator) {
                continue;
            }
            reflection_log_.push_back("reflected-generator " + source_slice(data.unit, item.span));
            return Flow{
                .kind = Flow::Kind::Value,
                .value = Value{
                    .kind = Value::Kind::FunctionInfo,
                    .function = FunctionHandle{
                        .def = def,
                        .name = data.name,
                        .is_public = data.is_pub,
                    },
                },
            };
        }
        return error(std::format("unknown generator `{}`", args[0].text));
    }
    if (name == "apply") {
        if (args.size() != 2 || args[0].kind != Value::Kind::FunctionInfo ||
            !args[0].function.def.valid() || args[1].kind != Value::Kind::TypeInfo ||
            !args[1].type) {
            return error("meta.apply expects a generator and a target type");
        }
        const sema::DefId generator = args[0].function.def;
        const sema::Def& generator_data = resolved_.package.defs[generator];
        if (generator_data.kind != sema::DefKind::Fn || !generator_data.item.valid() ||
            !std::holds_alternative<front::FnItem>(
                resolved_.package.ast(generator_data.unit).items[generator_data.item].data
            ) ||
            !std::get<front::FnItem>(
                 resolved_.package.ast(generator_data.unit).items[generator_data.item].data
            )
                 .is_generator) {
            return error("meta.apply expects a generator function");
        }
        if (std::ranges::find(generator_stack_, generator) != generator_stack_.end()) {
            diagnostics_.error(
                meta_cycle_error,
                files_[unit],
                ast.exprs[call.receiver].span,
                std::format(
                    "generator cycle: `{}` is already active",
                    interner_.resolve(generator_data.name)
                )
            );
            failed_ = true;
            return Flow{};
        }
        const TypeHandlePtr& target_type = args[1].type;
        if (target_type->kind != TypeHandle::Kind::Sema || !target_type->def.valid()) {
            return error("meta.apply target must be a declared type");
        }
        const sema::DefId target_def = target_type->def;
        const sema::AdtInfo* target_info = typed_.adts.find(target_def);
        if (target_info == nullptr) {
            return error("meta.apply target must be a struct or enum");
        }
        if (applications_.size() >= max_generator_applications) {
            budget_error(
                unit,
                ast.exprs[call.receiver].span,
                std::format(
                    "generator application budget exceeded (limit {})",
                    max_generator_applications
                )
            );
            return Flow{};
        }
        const sema::Def& target_data = resolved_.package.defs[target_def];
        if (!target_data.item.valid()) {
            return error("meta.apply target has no declaration item");
        }
        applications_.push_back(
            GeneratorApplication{
                .generator = generator,
                .unit = target_data.unit,
                .target_item = target_data.item,
                .span = application_span_,
                .ancestors = generator_stack_,
            }
        );
        return Flow{.kind = Flow::Kind::Value, .value = none_value()};
    }
    if (name == "c_enum") {
        if (args.size() != 1 || args[0].kind != Value::Kind::String) {
            return error("meta.c_enum expects an enum name");
        }
        for (const auto& [key, entries] : metadata_) {
            for (const MetadataEntry& entry : entries) {
                if (entry.name != "c.enumeration" || entry.values.size() < 3 ||
                    !entry.values[0].has_text || entry.values[0].text != args[0].text ||
                    !entry.values[1].has_integer || !entry.values[2].has_integer) {
                    continue;
                }
                auto handle = std::make_shared<CEnumHandle>();
                handle->name = entry.values[0].text;
                handle->size = static_cast<std::uint32_t>(entry.values[1].integer);
                handle->is_signed = entry.values[2].integer != 0;
                for (std::size_t i = 3; i + 1 < entry.values.size(); i += 2) {
                    if (!entry.values[i].has_text || !entry.values[i + 1].has_integer) {
                        continue;
                    }
                    handle->members.push_back(
                        CEnumMemberHandle{
                            .name = entry.values[i].text,
                            .value = entry.values[i + 1].integer,
                        }
                    );
                }
                if (key.def < resolved_.package.defs.size()) {
                    const sema::DefId constant_def{key.def};
                    const sema::Def& constant_data = resolved_.package.defs[constant_def];
                    if (constant_data.item.valid()) {
                        reflection_log_.push_back(
                            "reflected-c-enum " +
                            source_slice(
                                constant_data.unit,
                                resolved_.package.ast(constant_data.unit)
                                    .items[constant_data.item]
                                    .span
                            )
                        );
                    }
                }
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = Value{
                        .kind = Value::Kind::CTypeInfo,
                        .c_enum = std::move(handle),
                    },
                };
            }
        }
        return error(std::format("unknown C enum `{}`", args[0].text));
    }
    if (name == "c_info") {
        if (args.size() != 1 || args[0].kind != Value::Kind::TypeInfo || !args[0].type) {
            return error("meta.c_info expects a type");
        }
        return Flow{
            .kind = Flow::Kind::Value,
            .value = Value{.kind = Value::Kind::CTypeInfo, .type = args[0].type},
        };
    }
    if (name == "type_of") {
        const auto generics = ast.type_lists[call.generics];
        if (generics.size() != 1) {
            return error("meta.type_of expects one type argument");
        }
        TypeHandlePtr type = type_from_ast(unit, generics[0]);
        if (!type) {
            return error("cannot resolve reflection type");
        }
        reflection_log_.push_back("reflected " + describe_type_dependency(type, 0));
        return Flow{
            .kind = Flow::Kind::Value,
            .value = Value{.kind = Value::Kind::TypeInfo, .type = std::move(type)},
        };
    }
    if (name == "method") {
        if (args.size() != 1 || args[0].kind != Value::Kind::String) {
            return error("meta.method expects a name");
        }
        auto method = std::make_shared<MethodSpec>();
        method->name = interner_.intern(args[0].text);
        return Flow{
            .kind = Flow::Kind::Value,
            .value = Value{.kind = Value::Kind::MethodBuilder, .method = std::move(method)},
        };
    }
    if (name == "block") {
        if (!args.empty()) {
            return error("meta.block takes no arguments");
        }
        return Flow{
            .kind = Flow::Kind::Value,
            .value = Value{
                .kind = Value::Kind::BlockBuilder,
                .block = std::make_shared<std::vector<ExprSpecPtr>>(),
            },
        };
    }
    if (name == "ref_of") {
        if (args.size() != 1 || args[0].kind != Value::Kind::TypeInfo || !args[0].type) {
            return error("meta.ref_of expects a type");
        }
        auto ref = std::make_shared<TypeHandle>(TypeHandle{
            .kind = TypeHandle::Kind::Ref,
            .is_mut = false,
            .inner = args[0].type,
        });
        return Flow{
            .kind = Flow::Kind::Value,
            .value = Value{.kind = Value::Kind::TypeInfo, .type = std::move(ref)},
        };
    }
    if (name == "param") {
        if (args.size() != 1 || args[0].kind != Value::Kind::String) {
            return error("meta.param expects a parameter name");
        }
        auto spec = std::make_shared<ExprSpec>();
        spec->kind = ExprSpec::Kind::Param;
        spec->symbol = interner_.intern(args[0].text);
        return Flow{
            .kind = Flow::Kind::Value,
            .value = Value{.kind = Value::Kind::ExprBuilder, .expr = std::move(spec)},
        };
    }
    if (name == "if_then_return") {
        if (args.size() != 2 || args[0].kind != Value::Kind::ExprBuilder || !args[0].expr ||
            args[1].kind != Value::Kind::ExprBuilder || !args[1].expr) {
            return error("meta.if_then_return expects a condition and value");
        }
        auto spec = std::make_shared<ExprSpec>();
        spec->kind = ExprSpec::Kind::IfThenReturn;
        spec->lhs = args[0].expr;
        spec->rhs = args[1].expr;
        return Flow{
            .kind = Flow::Kind::Value,
            .value = Value{.kind = Value::Kind::ExprBuilder, .expr = std::move(spec)},
        };
    }
    if (name == "self_field") {
        if (args.size() != 1 || args[0].kind != Value::Kind::FieldInfo) {
            return error("meta.self_field expects a field");
        }
        auto spec = std::make_shared<ExprSpec>();
        spec->kind = ExprSpec::Kind::SelfField;
        spec->field = args[0].field.name;
        return Flow{
            .kind = Flow::Kind::Value,
            .value = Value{.kind = Value::Kind::ExprBuilder, .expr = std::move(spec)},
        };
    }
    if (name == "param_field") {
        if (args.size() != 2 || args[0].kind != Value::Kind::String ||
            args[1].kind != Value::Kind::FieldInfo) {
            return error("meta.param_field expects a parameter name and field");
        }
        auto spec = std::make_shared<ExprSpec>();
        spec->kind = ExprSpec::Kind::ParamField;
        spec->symbol = interner_.intern(args[0].text);
        spec->field = args[1].field.name;
        return Flow{
            .kind = Flow::Kind::Value,
            .value = Value{.kind = Value::Kind::ExprBuilder, .expr = std::move(spec)},
        };
    }
    if (name == "eq" || name == "ne") {
        if (args.size() != 2 || args[0].kind != Value::Kind::ExprBuilder ||
            args[1].kind != Value::Kind::ExprBuilder || !args[0].expr || !args[1].expr) {
            return error("meta.eq expects two expressions");
        }
        auto spec = std::make_shared<ExprSpec>();
        spec->kind = ExprSpec::Kind::Binary;
        spec->op = name == "eq" ? front::BinaryOp::Eq : front::BinaryOp::Ne;
        spec->lhs = args[0].expr;
        spec->rhs = args[1].expr;
        return Flow{
            .kind = Flow::Kind::Value,
            .value = Value{.kind = Value::Kind::ExprBuilder, .expr = std::move(spec)},
        };
    }
    if (name == "bool_value") {
        if (args.size() != 1 || args[0].kind != Value::Kind::Bool) {
            return error("meta.bool_value expects a bool");
        }
        auto spec = std::make_shared<ExprSpec>();
        spec->kind = ExprSpec::Kind::BoolLiteral;
        spec->boolean = args[0].boolean;
        return Flow{
            .kind = Flow::Kind::Value,
            .value = Value{.kind = Value::Kind::ExprBuilder, .expr = std::move(spec)},
        };
    }
    if (name == "int_value") {
        if (args.size() != 1 || args[0].kind != Value::Kind::Int) {
            return error("meta.int_value expects an integer");
        }
        auto spec = std::make_shared<ExprSpec>();
        spec->kind = ExprSpec::Kind::IntLiteral;
        spec->integer = args[0].integer;
        return Flow{
            .kind = Flow::Kind::Value,
            .value = Value{.kind = Value::Kind::ExprBuilder, .expr = std::move(spec)},
        };
    }
    if (name == "string_value") {
        if (args.size() != 1 || args[0].kind != Value::Kind::String) {
            return error("meta.string_value expects a string");
        }
        if (args[0].text.size() > max_generator_string_bytes) {
            budget_error(
                unit,
                ast.exprs[call.receiver].span,
                std::format(
                    "generator string budget exceeded (limit {} bytes)",
                    max_generator_string_bytes
                )
            );
            return Flow{};
        }
        auto spec = std::make_shared<ExprSpec>();
        spec->kind = ExprSpec::Kind::StringLiteral;
        spec->text = args[0].text;
        return Flow{
            .kind = Flow::Kind::Value,
            .value = Value{.kind = Value::Kind::ExprBuilder, .expr = std::move(spec)},
        };
    }
    if (name == "shape_value") {
        if (args.size() != 3 || args[0].kind != Value::Kind::String ||
            args[1].kind != Value::Kind::Int || args[2].kind != Value::Kind::String) {
            return error("meta.shape_value expects a name, count and fields");
        }
        if (args[0].text.size() + args[2].text.size() > max_generator_string_bytes) {
            budget_error(
                unit,
                ast.exprs[call.receiver].span,
                std::format(
                    "generator string budget exceeded (limit {} bytes)",
                    max_generator_string_bytes
                )
            );
            return Flow{};
        }
        auto spec = std::make_shared<ExprSpec>();
        spec->kind = ExprSpec::Kind::ShapeLiteral;
        spec->text = args[0].text;
        spec->integer = args[1].integer;
        spec->fields_text = args[2].text;
        return Flow{
            .kind = Flow::Kind::Value,
            .value = Value{.kind = Value::Kind::ExprBuilder, .expr = std::move(spec)},
        };
    }
    if (name == "return_value") {
        if (args.size() != 1 || args[0].kind != Value::Kind::ExprBuilder || !args[0].expr) {
            return error("meta.return_value expects an expression");
        }
        auto spec = std::make_shared<ExprSpec>();
        spec->kind = ExprSpec::Kind::Return;
        spec->lhs = args[0].expr;
        return Flow{
            .kind = Flow::Kind::Value,
            .value = Value{.kind = Value::Kind::ExprBuilder, .expr = std::move(spec)},
        };
    }
    if (name == "if_not_return_false") {
        if (args.size() != 1 || args[0].kind != Value::Kind::ExprBuilder || !args[0].expr) {
            return error("meta.if_not_return_false expects a condition");
        }
        auto spec = std::make_shared<ExprSpec>();
        spec->kind = ExprSpec::Kind::IfNotReturnFalse;
        spec->lhs = args[0].expr;
        return Flow{
            .kind = Flow::Kind::Value,
            .value = Value{.kind = Value::Kind::ExprBuilder, .expr = std::move(spec)},
        };
    }
    if (name == "append") {
        if (args.size() != 2 || args[0].kind != Value::Kind::BlockBuilder || !args[0].block ||
            args[1].kind != Value::Kind::ExprBuilder || !args[1].expr) {
            return error("meta.append expects a block and a statement");
        }
        args[0].block->push_back(args[1].expr);
        return Flow{.kind = Flow::Kind::Value, .value = args[0]};
    }
    if (name == "require_eq" || name == "require_copy") {
        if (args.size() != 1 || args[0].kind != Value::Kind::TypeInfo || !args[0].type) {
            return error("require expects a type");
        }
        const std::string_view interface_name = name == "require_eq" ? "Eq" : "Copy";
        const base::Symbol symbol = interner_.intern(interface_name);
        const sema::DefId iface = resolved_.package.builtins.find(symbol);
        if (!iface.valid() || !require_interface(args[0].type, iface, application_span_)) {
            failed_ = true;
            return Flow{};
        }
        return Flow{.kind = Flow::Kind::Value, .value = none_value()};
    }
    if (name == "function") {
        if (args.size() != 1 || args[0].kind != Value::Kind::String) {
            return error("meta.function expects a function name");
        }
        const base::Symbol wanted = interner_.intern(args[0].text);
        const sema::Package& package = resolved_.package;
        for (std::uint32_t index = 0; index < package.defs.size(); ++index) {
            const sema::DefId def{index};
            const sema::Def& data = package.defs[def];
            if (data.kind != sema::DefKind::Fn || data.name != wanted || !data.item.valid()) {
                continue;
            }
            const front::Item& item = package.ast(data.unit).items[data.item];
            const auto* fn = std::get_if<front::FnItem>(&item.data);
            if (fn == nullptr || fn->is_generator) {
                continue;
            }
            const sema::FnSig* sig = typed_.sigs.fn(def);
            if (sig == nullptr) {
                continue;
            }
            reflection_log_.push_back(describe_function_dependency(def));
            return Flow{
                .kind = Flow::Kind::Value,
                .value = Value{
                    .kind = Value::Kind::FunctionInfo,
                    .function = FunctionHandle{
                        .def = def,
                        .name = data.name,
                        .c_symbol = sig->c_symbol,
                        .is_public = data.is_pub,
                        .is_static = sig->is_static,
                        .is_const = fn->is_const,
                        .is_unsafe = sig->is_unsafe,
                        .is_variadic = sig->is_c_variadic,
                        .is_extern_c = sig->is_extern_c,
                        .parameter_count =
                            static_cast<std::uint32_t>(typed_.types.args(sig->type).size()),
                    },
                },
            };
        }
        return error("meta.function could not find that function");
    }
    if (name == "require_inspect" || name == "require_construct" || name == "require_mutate") {
        if (args.size() != 1 || args[0].kind != Value::Kind::TypeInfo || !args[0].type) {
            return error("require_construct/require_mutate expect a type");
        }
        const TypeHandlePtr& type = args[0].type;
        if (type->kind != TypeHandle::Kind::Sema || !type->def.valid()) {
            return error("capability grants apply to declared types");
        }
        const std::uint8_t needed =
            name == "require_inspect" ? 1U : (name == "require_construct" ? 2U : 4U);
        const auto found = grants_.find(type->def.value);
        const bool attached = name == "require_inspect" &&
            (type->def == current_target_ ||
             resolved_.package.defs[type->def].module ==
                 resolved_.package.unit_modules[current_unit_]);
        if (!attached && (found == grants_.end() || (found->second & needed) == 0)) {
            diagnostics_.error(
                meta_type_error,
                files_[application_unit_],
                application_span_,
                std::format(
                    "type `{}` lacks the `@meta.{}` grant",
                    type_label(type),
                    name == "require_inspect"
                        ? "grant_inspect"
                        : (name == "require_construct" ? "grant_construct" : "grant_mutate")
                )
            );
            failed_ = true;
            return Flow{};
        }
        return Flow{.kind = Flow::Kind::Value, .value = none_value()};
    }
    if (name == "emit_shape_read" || name == "emit_shape_mutate" ||
        name == "emit_shape_construct") {
        if (args.size() != 1 || args[0].kind != Value::Kind::TypeInfo || !args[0].type) {
            return error("shape hook emission expects a target type");
        }
        const TypeHandlePtr& type = args[0].type;
        if (type->kind != TypeHandle::Kind::Sema || !type->def.valid()) {
            return error("shape hooks need a declared type");
        }
        const sema::DefId target = type->def;
        const sema::AdtInfo* info = typed_.adts.find(target);
        if (info == nullptr) {
            return error("shape field hooks need a struct or enum target");
        }
        const std::string_view grant_name = name == "emit_shape_read"
            ? "grant_inspect"
            : (name == "emit_shape_mutate" ? "grant_mutate" : "grant_construct");
        const std::uint8_t needed =
            name == "emit_shape_read" ? 1U : (name == "emit_shape_mutate" ? 4U : 2U);
        const auto found = grants_.find(target.value);
        const bool attached = name == "emit_shape_read" &&
            (target == current_target_ ||
             resolved_.package.defs[target].module ==
                 resolved_.package.unit_modules[current_unit_]);
        if (!attached && (found == grants_.end() || (found->second & needed) == 0)) {
            diagnostics_.error(
                meta_type_error,
                files_[application_unit_],
                application_span_,
                std::format(
                    "type `{}` lacks the `@meta.{}` grant before emitting shape hooks",
                    type_label(type),
                    grant_name
                )
            );
            failed_ = true;
            return Flow{};
        }
        if (!reserve_declaration(unit, ast.exprs[call.receiver].span)) {
            return Flow{};
        }
        ShapeHookKind kind = ShapeHookKind::Read;
        if (name == "emit_shape_mutate") {
            kind = ShapeHookKind::Mutate;
        } else if (name == "emit_shape_construct") {
            kind = ShapeHookKind::Construct;
        }
        shape_hooks_.push_back(
            ShapeHookRequest{
                .target = target,
                .kind = kind,
                .span = application_span_,
                .generator = current_generator_,
                .application_unit = application_unit_,
                .application_span = application_span_,
                .generator_unit = current_generator_unit_,
                .generator_span = current_generator_span_,
            }
        );
        return Flow{.kind = Flow::Kind::Value, .value = none_value()};
    }
    if (name == "emit_conformance") {
        if (args.size() != 2 || args[0].kind != Value::Kind::TypeInfo || !args[0].type ||
            args[1].kind != Value::Kind::TypeInfo || !args[1].type) {
            return error("meta.emit_conformance expects a target type and interface");
        }
        if (args[0].type->kind != TypeHandle::Kind::Sema || !args[0].type->def.valid()) {
            return error("meta.emit_conformance target must be a declared type");
        }
        if (args[1].type->kind != TypeHandle::Kind::Interface) {
            return error("meta.emit_conformance interface must be an interface type");
        }
        if (!reserve_declaration(unit, ast.exprs[call.receiver].span)) {
            return Flow{};
        }
        emitted_.push_back(
            EmittedImpl{
                .target = args[0].type->def,
                .interface = args[1].type->def,
                .method = nullptr,
                .span = application_span_,
                .generator = current_generator_,
                .application_unit = application_unit_,
                .application_span = application_span_,
                .generator_unit = current_generator_unit_,
                .generator_span = current_generator_span_,
            }
        );
        return Flow{.kind = Flow::Kind::Value, .value = none_value()};
    }
    if (name == "emit_impl") {
        if (args.size() != 3 || args[0].kind != Value::Kind::TypeInfo || !args[0].type ||
            args[1].kind != Value::Kind::TypeInfo || !args[1].type ||
            args[2].kind != Value::Kind::MethodBuilder || !args[2].method) {
            return error("meta.emit_impl expects a target type, interface and method");
        }
        const TypeHandlePtr& target = args[0].type;
        const TypeHandlePtr& iface = args[1].type;
        if (target->kind != TypeHandle::Kind::Sema || !target->def.valid()) {
            return error("meta.emit_impl target must be a declared type");
        }
        if (iface->kind != TypeHandle::Kind::Interface) {
            return error("meta.emit_impl interface must be an interface type");
        }
        if (!reserve_declaration(unit, ast.exprs[call.receiver].span)) {
            return Flow{};
        }
        emitted_.push_back(
            EmittedImpl{
                .target = target->def,
                .interface = iface->def,
                .method = args[2].method,
                .span = application_span_,
                .generator = current_generator_,
                .application_unit = application_unit_,
                .application_span = application_span_,
                .generator_unit = current_generator_unit_,
                .generator_span = current_generator_span_,
            }
        );
        return Flow{.kind = Flow::Kind::Value, .value = none_value()};
    }

    return error(std::format("unknown meta function `{}`", name));
}

} // namespace mosaic::meta
