#include "expand.hpp"

#include <format>

#include "types/layout.hpp"
#include "types/store.hpp"
#include <span>
#include <variant>

namespace mosaic::meta {

namespace {

constexpr std::string_view meta_eval_error = "E-META-EVAL";

Value none_value() {
    return Value{.kind = Value::Kind::None};
}

Value int_value(std::int64_t value) {
    return Value{.kind = Value::Kind::Int, .integer = value};
}

Value bool_value(bool value) {
    return Value{.kind = Value::Kind::Bool, .boolean = value};
}

Value string_value(std::string value) {
    return Value{.kind = Value::Kind::String, .text = std::move(value)};
}

}

void Expander::bind_pattern(std::uint32_t unit, front::PatternId pattern, const Value& value) {
    if (!pattern.valid()) {
        return;
    }
    const front::Ast& ast = asts_[unit];
    if (std::holds_alternative<front::WildcardPattern>(ast.patterns[pattern].data)) {
        return;
    }
    if (!std::holds_alternative<front::BindingPattern>(ast.patterns[pattern].data)) {
        return;
    }
    const sema::Resolution& resolution = resolved_.units[unit].of(pattern);
    if (resolution.kind == sema::ResKind::Local) {
        locals_[resolution.id] = value;
    }
}

Expander::Flow Expander::eval_expr(std::uint32_t unit, front::ExprId id, std::size_t depth) {
    if (failed_ || !id.valid()) {
        return Flow{};
    }

    const front::Ast& ast = asts_[unit];
    const front::ExprData& data = ast.exprs[id].data;
    const base::Span span = ast.exprs[id].span;
    if (depth > max_generator_depth) {
        budget_error(
            unit,
            span,
            std::format("generator recursion budget exceeded (limit {})", max_generator_depth)
        );
        return Flow{};
    }
    if (steps_ >= max_generator_steps) {
        budget_error(
            unit,
            span,
            std::format("generator instruction budget exceeded (limit {})", max_generator_steps)
        );
        return Flow{};
    }
    ++steps_;

    if (const auto* literal = std::get_if<front::LiteralExpr>(&data)) {
        switch (literal->literal.kind) {
        case front::LiteralKind::Integer:
            return Flow{
                .kind = Flow::Kind::Value,
                .value = int_value(static_cast<std::int64_t>(literal->literal.integer())),
            };
        case front::LiteralKind::True:
            return Flow{.kind = Flow::Kind::Value, .value = bool_value(true)};
        case front::LiteralKind::False:
            return Flow{.kind = Flow::Kind::Value, .value = bool_value(false)};
        case front::LiteralKind::String:
        case front::LiteralKind::CString:
            return Flow{
                .kind = Flow::Kind::Value,
                .value = string_value(std::string(ast.strings[literal->literal.bytes()])),
            };
        default:
            diagnostics_
                .error(meta_eval_error, files_[unit], span, "unsupported literal in generator");
            failed_ = true;
            return Flow{};
        }
    }

    if (const auto* name = std::get_if<front::NameExpr>(&data)) {
        const sema::Resolution& resolution = resolved_.units[unit].of(id);
        if (resolution.kind == sema::ResKind::Local) {
            const auto found = locals_.find(resolution.id);
            if (found == locals_.end()) {
                diagnostics_.error(
                    meta_eval_error,
                    files_[unit],
                    span,
                    std::format("local `{}` is not bound", interner_.resolve(name->name))
                );
                failed_ = true;
                return Flow{};
            }
            return Flow{.kind = Flow::Kind::Value, .value = found->second};
        }
        return Flow{.kind = Flow::Kind::Value, .value = none_value()};
    }

    if (const auto* unary = std::get_if<front::UnaryExpr>(&data)) {
        const Flow operand = eval_expr(unit, unary->operand, depth + 1);
        if (operand.kind != Flow::Kind::Value) {
            return operand;
        }
        if (unary->op == front::UnaryOp::Not && operand.value.kind == Value::Kind::Bool) {
            return Flow{.kind = Flow::Kind::Value, .value = bool_value(!operand.value.boolean)};
        }
        if (unary->op == front::UnaryOp::Negate && operand.value.kind == Value::Kind::Int) {
            return Flow{.kind = Flow::Kind::Value, .value = int_value(-operand.value.integer)};
        }
        failed_ = true;
        return Flow{};
    }

    if (const auto* binary = std::get_if<front::BinaryExpr>(&data)) {
        if (binary->op == front::BinaryOp::Assign) {
            if (const auto* target = std::get_if<front::NameExpr>(&ast.exprs[binary->lhs].data)) {
                const sema::Resolution& resolution = resolved_.units[unit].of(binary->lhs);
                if (resolution.kind == sema::ResKind::Local) {
                    const Flow value = eval_expr(unit, binary->rhs, depth + 1);
                    if (value.kind == Flow::Kind::Value) {
                        locals_[resolution.id] = value.value;
                    }
                    static_cast<void>(target);
                    return value;
                }
            }
            diagnostics_.error(
                meta_eval_error,
                files_[unit],
                span,
                "generator assignment target must be a local"
            );
            failed_ = true;
            return Flow{};
        }
        const Flow lhs = eval_expr(unit, binary->lhs, depth + 1);
        if (lhs.kind != Flow::Kind::Value) {
            return lhs;
        }
        if (binary->op == front::BinaryOp::And && lhs.value.kind == Value::Kind::Bool &&
            !lhs.value.boolean) {
            return Flow{.kind = Flow::Kind::Value, .value = bool_value(false)};
        }
        if (binary->op == front::BinaryOp::Or && lhs.value.kind == Value::Kind::Bool &&
            lhs.value.boolean) {
            return Flow{.kind = Flow::Kind::Value, .value = bool_value(true)};
        }
        const Flow rhs = eval_expr(unit, binary->rhs, depth + 1);
        if (rhs.kind != Flow::Kind::Value) {
            return rhs;
        }
        const Value& l = lhs.value;
        const Value& r = rhs.value;
        const auto compare = [&](const auto& operation) -> Flow {
            bool result = false;
            if (l.kind == Value::Kind::Int && r.kind == Value::Kind::Int) {
                result = operation(l.integer, r.integer);
            } else if (l.kind == Value::Kind::Bool && r.kind == Value::Kind::Bool) {
                result = operation(l.boolean, r.boolean);
            } else if (l.kind == Value::Kind::String && r.kind == Value::Kind::String) {
                result = operation(l.text, r.text);
            } else {
                failed_ = true;
                return Flow{};
            }
            return Flow{.kind = Flow::Kind::Value, .value = bool_value(result)};
        };
        switch (binary->op) {
        case front::BinaryOp::Eq:
            return compare([](const auto& a, const auto& b) {
                return a == b;
            });
        case front::BinaryOp::Ne:
            return compare([](const auto& a, const auto& b) {
                return a != b;
            });
        case front::BinaryOp::Lt:
            return compare([](const auto& a, const auto& b) {
                return a < b;
            });
        case front::BinaryOp::Le:
            return compare([](const auto& a, const auto& b) {
                return a <= b;
            });
        case front::BinaryOp::Gt:
            return compare([](const auto& a, const auto& b) {
                return a > b;
            });
        case front::BinaryOp::Ge:
            return compare([](const auto& a, const auto& b) {
                return a >= b;
            });
        case front::BinaryOp::And:
            return Flow{.kind = Flow::Kind::Value, .value = bool_value(l.boolean && r.boolean)};
        case front::BinaryOp::Or:
            return Flow{.kind = Flow::Kind::Value, .value = bool_value(l.boolean || r.boolean)};
        case front::BinaryOp::Add:
            if (l.kind == Value::Kind::Int && r.kind == Value::Kind::Int) {
                return Flow{.kind = Flow::Kind::Value, .value = int_value(l.integer + r.integer)};
            }
            if (l.kind == Value::Kind::String && r.kind == Value::Kind::String) {
                if (l.text.size() + r.text.size() > max_generator_string_bytes) {
                    budget_error(
                        unit,
                        span,
                        std::format(
                            "generator string budget exceeded (limit {} bytes)",
                            max_generator_string_bytes
                        )
                    );
                    return Flow{};
                }
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = string_value(l.text + r.text),
                };
            }
            break;
        default:
            break;
        }
        diagnostics_.error(meta_eval_error, files_[unit], span, "unsupported generator operator");
        failed_ = true;
        return Flow{};
    }

    if (const auto* field = std::get_if<front::FieldExpr>(&data)) {
        const Flow base = eval_expr(unit, field->base, depth + 1);
        if (base.kind != Flow::Kind::Value) {
            return base;
        }
        const std::string_view name = interner_.resolve(field->name);
        const Value& value = base.value;
        if (value.kind == Value::Kind::CTypeInfo && value.c_enum) {
            if (name == "is_c_enum") {
                return Flow{.kind = Flow::Kind::Value, .value = bool_value(true)};
            }
            if (name == "is_c_imported") {
                return Flow{.kind = Flow::Kind::Value, .value = bool_value(true)};
            }
            if (name == "name") {
                return Flow{.kind = Flow::Kind::Value, .value = string_value(value.c_enum->name)};
            }
            if (name == "size") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = int_value(static_cast<std::int64_t>(value.c_enum->size)),
                };
            }
            if (name == "is_signed") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = bool_value(value.c_enum->is_signed),
                };
            }
            if (name == "members") {
                auto out = std::make_shared<std::vector<Value>>();
                for (const CEnumMemberHandle& member : value.c_enum->members) {
                    out->push_back(
                        Value{
                            .kind = Value::Kind::CEnumMemberInfo,
                            .c_enum_member = std::make_shared<CEnumMemberHandle>(member),
                        }
                    );
                }
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = Value{.kind = Value::Kind::List, .list = std::move(out)},
                };
            }
            failed_ = true;
            return Flow{};
        }
        if ((value.kind == Value::Kind::TypeInfo || value.kind == Value::Kind::CTypeInfo) &&
            value.type) {
            if (name == "name") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = string_value(type_label(value.type))
                };
            }
            if (name == "ty") {
                return Flow{.kind = Flow::Kind::Value, .value = value};
            }
            if ((name == "can_inspect" || name == "can_construct" || name == "can_mutate") &&
                value.type->kind == TypeHandle::Kind::Sema && value.type->def.valid()) {
                const auto found = grants_.find(value.type->def.value);
                const bool attached = value.type->def == current_target_ ||
                    resolved_.package.defs[value.type->def].module ==
                        resolved_.package.unit_modules[current_unit_];
                bool allowed = false;
                if (name == "can_inspect") {
                    allowed = attached || (found != grants_.end() && (found->second & 1U) != 0);
                } else if (name == "can_construct") {
                    allowed = found != grants_.end() && (found->second & 2U) != 0;
                } else {
                    allowed = found != grants_.end() && (found->second & 4U) != 0;
                }
                return Flow{.kind = Flow::Kind::Value, .value = bool_value(allowed)};
            }
            if (name == "is_c_type" && value.type->kind == TypeHandle::Kind::Sema) {
                const sema::TypeKind kind = typed_.types.kind(value.type->type);
                const bool c_type = kind == sema::TypeKind::CChar ||
                    kind == sema::TypeKind::CShort || kind == sema::TypeKind::CInt ||
                    kind == sema::TypeKind::CLong || kind == sema::TypeKind::CLongLong ||
                    kind == sema::TypeKind::CUChar || kind == sema::TypeKind::CUShort ||
                    kind == sema::TypeKind::CUInt || kind == sema::TypeKind::CULong ||
                    kind == sema::TypeKind::CULongLong || kind == sema::TypeKind::CFloat ||
                    kind == sema::TypeKind::CDouble || kind == sema::TypeKind::CSize;
                return Flow{.kind = Flow::Kind::Value, .value = bool_value(c_type)};
            }
            if (name == "is_c_enum") {
                return Flow{.kind = Flow::Kind::Value, .value = bool_value(false)};
            }
            if (name == "is_c_scalar" && value.type->kind == TypeHandle::Kind::Sema) {
                const sema::TypeKind kind = typed_.types.kind(value.type->type);
                const bool c_type = kind == sema::TypeKind::CChar ||
                    kind == sema::TypeKind::CShort || kind == sema::TypeKind::CInt ||
                    kind == sema::TypeKind::CLong || kind == sema::TypeKind::CLongLong ||
                    kind == sema::TypeKind::CUChar || kind == sema::TypeKind::CUShort ||
                    kind == sema::TypeKind::CUInt || kind == sema::TypeKind::CULong ||
                    kind == sema::TypeKind::CULongLong || kind == sema::TypeKind::CFloat ||
                    kind == sema::TypeKind::CDouble || kind == sema::TypeKind::CSize;
                return Flow{.kind = Flow::Kind::Value, .value = bool_value(c_type)};
            }
            if (value.type->kind == TypeHandle::Kind::Sema &&
                typed_.types.kind(value.type->type) == sema::TypeKind::Adt) {
                const sema::DefId def = typed_.types.adt_def(value.type->type);
                const sema::AdtInfo* info = typed_.adts.find(def);
                if (info == nullptr) {
                    return Flow{.kind = Flow::Kind::Value, .value = bool_value(false)};
                }
                if (name == "is_repr_c") {
                    return Flow{.kind = Flow::Kind::Value, .value = bool_value(info->repr_c)};
                }
                if (name == "is_union") {
                    return Flow{.kind = Flow::Kind::Value, .value = bool_value(info->is_union)};
                }
                if (name == "is_packed") {
                    return Flow{.kind = Flow::Kind::Value, .value = bool_value(info->packed)};
                }
                if (name == "repr_align") {
                    return Flow{
                        .kind = Flow::Kind::Value,
                        .value = int_value(static_cast<std::int64_t>(info->align)),
                    };
                }
                if (name == "is_c_imported") {
                    const sema::Def& def_data = resolved_.package.defs[def];
                    const std::string_view module_path =
                        def_data.module.value < resolved_.package.modules.size()
                        ? interner_.resolve(resolved_.package.modules[def_data.module].path)
                        : std::string_view{};
                    return Flow{
                        .kind = Flow::Kind::Value,
                        .value = bool_value(module_path.starts_with("c.h_")),
                    };
                }
                if (name == "bitfields") {
                    auto out = std::make_shared<std::vector<Value>>();
                    for (std::uint32_t index = 0; index < resolved_.package.defs.size(); ++index) {
                        const sema::DefId fn_def{index};
                        const sema::FnSig* sig = typed_.sigs.fn(fn_def);
                        if (sig == nullptr || !sig->bitfield) {
                            continue;
                        }
                        if (!interner_.resolve(resolved_.package.defs[fn_def].name)
                                 .starts_with("__mosaic_bf_get_")) {
                            continue;
                        }
                        const auto args = typed_.types.args(sig->type);
                        if (args.empty() || typed_.types.kind(args[0]) != sema::TypeKind::Raw) {
                            continue;
                        }
                        const sema::TypeRef pointee = typed_.types.inner(args[0]);
                        if (typed_.types.kind(pointee) != sema::TypeKind::Adt ||
                            typed_.types.adt_def(pointee) != def) {
                            continue;
                        }
                        const sema::BitfieldAccess& access = *sig->bitfield;
                        const base::Symbol field_name = access.name.empty()
                            ? resolved_.package.defs[fn_def].name
                            : interner_.intern(access.name);
                        out->push_back(
                            Value{
                                .kind = Value::Kind::BitfieldInfo,
                                .bitfield = BitfieldHandle{
                                    .name = field_name,
                                    .offset = access.offset,
                                    .width = access.width,
                                    .is_signed = access.is_signed,
                                    .type = typed_.types.ret(sig->type),
                                },
                            }
                        );
                    }
                    return Flow{
                        .kind = Flow::Kind::Value,
                        .value = Value{.kind = Value::Kind::List, .list = std::move(out)},
                    };
                }
            }
            if (name == "size" || name == "align" || name == "layout_known") {
                if (value.type->kind == TypeHandle::Kind::Sema &&
                    typed_.types.kind(value.type->type) == sema::TypeKind::Adt) {
                    const sema::DefId adt = typed_.types.adt_def(value.type->type);
                    const auto recorded =
                        metadata_.find(MetadataKey{.def = adt.value, .field = -1});
                    if (recorded != metadata_.end()) {
                        for (const MetadataEntry& entry : recorded->second) {
                            if (entry.name == "c.layout" && entry.values.size() == 2 &&
                                entry.values[0].has_integer && entry.values[1].has_integer) {
                                if (name == "layout_known") {
                                    return Flow{
                                        .kind = Flow::Kind::Value,
                                        .value = bool_value(true),
                                    };
                                }
                                return Flow{
                                    .kind = Flow::Kind::Value,
                                    .value = int_value(
                                        name == "size" ? entry.values[0].integer
                                                       : entry.values[1].integer
                                    ),
                                };
                            }
                        }
                    }
                }
                if (value.type->kind != TypeHandle::Kind::Sema) {
                    return Flow{.kind = Flow::Kind::Value, .value = int_value(0)};
                }
                interp::TypeStore store;
                interp::Layouts layouts(store, typed_);
                const interp::RType rtype = store.convert(typed_.types, value.type->type, {});
                const interp::Layout layout = layouts.of(rtype);
                if (name == "layout_known") {
                    return Flow{.kind = Flow::Kind::Value, .value = bool_value(layout.ok())};
                }
                if (!layout.ok()) {
                    return Flow{.kind = Flow::Kind::Value, .value = int_value(0)};
                }
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = int_value(
                        static_cast<std::int64_t>(name == "size" ? layout.size : layout.align)
                    ),
                };
            }
            if (name == "methods" && value.type->kind == TypeHandle::Kind::Interface &&
                value.type->def.valid()) {
                auto out = std::make_shared<std::vector<Value>>();
                const sema::Def& interface_def = resolved_.package.defs[value.type->def];
                if (interface_def.item.valid()) {
                    const front::Ast& interface_ast = resolved_.package.ast(interface_def.unit);
                    const front::Item& interface_item = interface_ast.items[interface_def.item];
                    if (const auto* decl =
                            std::get_if<front::InterfaceItem>(&interface_item.data)) {
                        for (const front::ItemId method_item :
                             interface_ast.item_lists[decl->methods]) {
                            const sema::DefId method_def =
                                resolved_.package.item_def(interface_def.unit, method_item);
                            const sema::FnSig* sig = typed_.sigs.fn(method_def);
                            if (!method_def.valid() || sig == nullptr) {
                                continue;
                            }
                            out->push_back(
                                Value{
                                    .kind = Value::Kind::FunctionInfo,
                                    .function = FunctionHandle{
                                        .def = method_def,
                                        .name = resolved_.package.defs[method_def].name,
                                        .is_public = true,
                                        .is_static = sig->is_static,
                                        .is_unsafe = sig->is_unsafe,
                                        .parameter_count = static_cast<std::uint32_t>(
                                            typed_.types.args(sig->type).size()
                                        ),
                                    },
                                }
                            );
                        }
                    }
                }
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = Value{.kind = Value::Kind::List, .list = std::move(out)},
                };
            }
            if (name == "is_enum" && value.type->kind == TypeHandle::Kind::Sema &&
                typed_.types.kind(value.type->type) == sema::TypeKind::Adt) {
                const sema::DefId def = typed_.types.adt_def(value.type->type);
                const sema::AdtInfo* info = typed_.adts.find(def);
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = bool_value(info != nullptr && info->is_enum),
                };
            }
            if (name == "variants" && value.type->kind == TypeHandle::Kind::Sema &&
                typed_.types.kind(value.type->type) == sema::TypeKind::Adt) {
                const sema::DefId def = typed_.types.adt_def(value.type->type);
                const sema::AdtInfo* info = typed_.adts.find(def);
                auto out = std::make_shared<std::vector<Value>>();
                if (info != nullptr && info->is_enum) {
                    for (std::uint32_t index = 0; index < info->count; ++index) {
                        const sema::VariantInfo& variant = typed_.adts.variants_of(*info)[index];
                        out->push_back(
                            Value{
                                .kind = Value::Kind::VariantInfo,
                                .variant = VariantHandle{
                                    .adt = def,
                                    .index = index,
                                    .name = variant.name,
                                    .payload_first = variant.first,
                                    .payload_count = variant.count,
                                },
                            }
                        );
                    }
                }
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = Value{.kind = Value::Kind::List, .list = std::move(out)},
                };
            }
            if (name == "fields" && value.type->kind == TypeHandle::Kind::Sema &&
                typed_.types.kind(value.type->type) == sema::TypeKind::Adt) {
                const sema::DefId def = typed_.types.adt_def(value.type->type);
                const sema::AdtInfo* info = typed_.adts.find(def);
                if (info != nullptr && !info->is_enum) {
                    const front::Ast& target_ast = asts_[resolved_.package.defs[def].unit];
                    const front::Item& target_item =
                        target_ast.items[resolved_.package.defs[def].item];
                    const auto* decl = std::get_if<front::StructItem>(&target_item.data);
                    const std::size_t fields = info->count;
                    auto out = std::make_shared<std::vector<Value>>();
                    out->reserve(fields);
                    const auto grant = grants_.find(def.value);
                    const bool type_grant = def == current_target_ ||
                        resolved_.package.defs[def].module ==
                            resolved_.package.unit_modules[current_unit_] ||
                        (grant != grants_.end() && (grant->second & 1U) != 0);
                    std::size_t index = 0;
                    for (const sema::Payload& payload : typed_.adts.fields(*info)) {
                        const bool is_pub = decl != nullptr && index < decl->fields.count
                            ? target_ast.fields[decl->fields][index].is_pub
                            : false;
                        bool field_grant = false;
                        if (!is_pub && !type_grant) {
                            const auto field_found = metadata_.find(
                                MetadataKey{
                                    .def = def.value,
                                    .field = static_cast<std::int32_t>(index),
                                }
                            );
                            if (field_found != metadata_.end()) {
                                for (const MetadataEntry& entry : field_found->second) {
                                    if (entry.name == "std.meta.grant_inspect") {
                                        field_grant = true;
                                    }
                                }
                            }
                        }
                        if (!is_pub && !type_grant && !field_grant) {
                            ++index;
                            continue;
                        }
                        out->push_back(
                            Value{
                                .kind = Value::Kind::FieldInfo,
                                .field = FieldHandle{
                                    .adt = def,
                                    .field_index = static_cast<std::uint32_t>(index),
                                    .is_pub = is_pub,
                                    .name = payload.name,
                                    .type = payload.type,
                                    .span = payload.span,
                                },
                            }
                        );
                        ++index;
                    }
                    return Flow{
                        .kind = Flow::Kind::Value,
                        .value = Value{.kind = Value::Kind::List, .list = std::move(out)},
                    };
                }
            }
            if (name == "attributes" && value.type->kind == TypeHandle::Kind::Sema &&
                value.type->def.valid()) {
                auto out = std::make_shared<std::vector<Value>>();
                const auto found =
                    metadata_.find(MetadataKey{.def = value.type->def.value, .field = -1});
                if (found != metadata_.end()) {
                    for (const MetadataEntry& entry : found->second) {
                        out->push_back(
                            Value{
                                .kind = Value::Kind::AttributeInfo,
                                .attribute = std::make_shared<MetadataEntry>(entry),
                            }
                        );
                    }
                }
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = Value{.kind = Value::Kind::List, .list = std::move(out)},
                };
            }
        }
        if (value.kind == Value::Kind::FieldInfo) {
            if (name == "name") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = string_value(std::string(interner_.resolve(value.field.name))),
                };
            }
            if (name == "ty") {
                TypeHandlePtr type = type_from_ref(value.field.type);
                if (!type) {
                    failed_ = true;
                    return Flow{};
                }
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = Value{.kind = Value::Kind::TypeInfo, .type = type}
                };
            }
            if (name == "is_pub") {
                return Flow{.kind = Flow::Kind::Value, .value = bool_value(value.field.is_pub)};
            }
            if (name == "offset" || name == "align") {
                interp::TypeStore store;
                interp::Layouts layouts(store, typed_);
                if (name == "offset") {
                    const TypeHandlePtr parent = type_from_def(value.field.adt);
                    if (!parent) {
                        return Flow{.kind = Flow::Kind::Value, .value = int_value(0)};
                    }
                    const interp::RType rtype = store.convert(typed_.types, parent->type, {});
                    const interp::Layout layout = layouts.of(rtype);
                    if (!layout.ok() || value.field.field_index >= 64) {
                        return Flow{.kind = Flow::Kind::Value, .value = int_value(0)};
                    }
                    return Flow{
                        .kind = Flow::Kind::Value,
                        .value = int_value(
                            static_cast<std::int64_t>(
                                layouts.field(layout, 0, value.field.field_index).offset
                            )
                        ),
                    };
                }
                const interp::RType rtype = store.convert(typed_.types, value.field.type, {});
                const interp::Layout layout = layouts.of(rtype);
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = int_value(static_cast<std::int64_t>(layout.ok() ? layout.align : 0)),
                };
            }
            if (name == "qualifiers") {
                const auto found = metadata_.find(
                    MetadataKey{
                        .def = value.field.adt.value,
                        .field = static_cast<std::int32_t>(value.field.field_index),
                    }
                );
                if (found != metadata_.end()) {
                    for (const MetadataEntry& entry : found->second) {
                        if (entry.name == "c.qualifier" && !entry.values.empty() &&
                            entry.values[0].has_text) {
                            return Flow{
                                .kind = Flow::Kind::Value,
                                .value = string_value(entry.values[0].text),
                            };
                        }
                    }
                }
                return Flow{.kind = Flow::Kind::Value, .value = string_value("")};
            }
            if (name == "is_pub") {
                return Flow{.kind = Flow::Kind::Value, .value = bool_value(value.field.is_pub)};
            }
            if (name == "attributes") {
                auto out = std::make_shared<std::vector<Value>>();
                const auto found = metadata_.find(
                    MetadataKey{
                        .def = value.field.adt.value,
                        .field = static_cast<std::int32_t>(value.field.field_index),
                    }
                );
                if (found != metadata_.end()) {
                    for (const MetadataEntry& entry : found->second) {
                        out->push_back(
                            Value{
                                .kind = Value::Kind::AttributeInfo,
                                .attribute = std::make_shared<MetadataEntry>(entry),
                            }
                        );
                    }
                }
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = Value{.kind = Value::Kind::List, .list = std::move(out)},
                };
            }
        }
        if (value.kind == Value::Kind::FunctionInfo) {
            if (name == "name") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = string_value(std::string(interner_.resolve(value.function.name))),
                };
            }
            if (name == "parameter_count") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = int_value(static_cast<std::int64_t>(value.function.parameter_count)),
                };
            }
            if (name == "is_public") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = bool_value(value.function.is_public),
                };
            }
            if (name == "is_static") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = bool_value(value.function.is_static),
                };
            }
            if (name == "is_const") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = bool_value(value.function.is_const),
                };
            }
            if (name == "is_unsafe") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = bool_value(value.function.is_unsafe),
                };
            }
            if (name == "c_symbol") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = string_value(value.function.c_symbol),
                };
            }
            if (name == "is_variadic") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = bool_value(value.function.is_variadic),
                };
            }
            if (name == "is_extern_c") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = bool_value(value.function.is_extern_c),
                };
            }
            if (name == "parameters") {
                auto out = std::make_shared<std::vector<Value>>();
                const sema::FnSig* sig = typed_.sigs.fn(value.function.def);
                if (sig != nullptr) {
                    const auto params = typed_.types.args(sig->type);
                    const auto qualifiers_found =
                        metadata_.find(MetadataKey{.def = value.function.def.value, .field = -1});
                    for (std::size_t index = 0; index < params.size(); ++index) {
                        std::string qualifiers;
                        if (qualifiers_found != metadata_.end()) {
                            for (const MetadataEntry& entry : qualifiers_found->second) {
                                if (entry.name == "c.param_qualifier" && entry.values.size() == 2 &&
                                    entry.values[0].has_integer &&
                                    entry.values[0].integer == static_cast<std::int64_t>(index) &&
                                    entry.values[1].has_text) {
                                    qualifiers = entry.values[1].text;
                                    break;
                                }
                            }
                        }
                        out->push_back(
                            Value{
                                .kind = Value::Kind::ParamInfo,
                                .param = ParamHandle{
                                    .index = static_cast<std::uint32_t>(index),
                                    .qualifiers = qualifiers,
                                    .type = params[index],
                                },
                            }
                        );
                    }
                }
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = Value{.kind = Value::Kind::List, .list = std::move(out)},
                };
            }
        }
        if (value.kind == Value::Kind::BitfieldInfo) {
            if (name == "name") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = string_value(std::string(interner_.resolve(value.bitfield.name))),
                };
            }
            if (name == "offset") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = int_value(static_cast<std::int64_t>(value.bitfield.offset)),
                };
            }
            if (name == "width") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = int_value(static_cast<std::int64_t>(value.bitfield.width)),
                };
            }
            if (name == "is_signed") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = bool_value(value.bitfield.is_signed),
                };
            }
            if (name == "ty") {
                const TypeHandlePtr type = type_from_ref(value.bitfield.type);
                if (!type) {
                    failed_ = true;
                    return Flow{};
                }
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = Value{.kind = Value::Kind::TypeInfo, .type = type},
                };
            }
        }
        if (value.kind == Value::Kind::ParamInfo) {
            if (name == "index") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = int_value(static_cast<std::int64_t>(value.param.index)),
                };
            }
            if (name == "qualifiers") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = string_value(value.param.qualifiers),
                };
            }
            if (name == "ty") {
                const TypeHandlePtr type = type_from_ref(value.param.type);
                if (!type) {
                    failed_ = true;
                    return Flow{};
                }
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = Value{.kind = Value::Kind::TypeInfo, .type = type},
                };
            }
        }
        if (value.kind == Value::Kind::CEnumMemberInfo && value.c_enum_member) {
            if (name == "name") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = string_value(value.c_enum_member->name),
                };
            }
            if (name == "value") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = int_value(value.c_enum_member->value),
                };
            }
        }
        if (value.kind == Value::Kind::VariantInfo) {
            if (name == "name") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = string_value(std::string(interner_.resolve(value.variant.name))),
                };
            }
            if (name == "fields") {
                auto out = std::make_shared<std::vector<Value>>();
                if (value.variant.adt.valid()) {
                    const sema::AdtInfo* info = typed_.adts.find(value.variant.adt);
                    if (info != nullptr && info->is_enum) {
                        const sema::VariantInfo& variant =
                            typed_.adts.variants_of(*info)[value.variant.index];
                        std::uint32_t payload_index = 0;
                        for (const sema::Payload& payload : typed_.adts.payload(variant)) {
                            base::Symbol field_name = payload.name;
                            if (payload.name_span.length() == 0) {
                                field_name = interner_.intern(std::to_string(payload_index));
                            }
                            out->push_back(
                                Value{
                                    .kind = Value::Kind::FieldInfo,
                                    .field = FieldHandle{
                                        .adt = value.variant.adt,
                                        .field_index = value.variant.index,
                                        .is_pub = true,
                                        .name = field_name,
                                        .type = payload.type,
                                        .span = payload.span,
                                    },
                                }
                            );
                            ++payload_index;
                        }
                    }
                }
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = Value{.kind = Value::Kind::List, .list = std::move(out)},
                };
            }
        }
        if (value.kind == Value::Kind::AttributeInfo && value.attribute) {
            if (name == "name") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = string_value(value.attribute->name)
                };
            }
            if (name == "text" && !value.attribute->values.empty() &&
                value.attribute->values[0].has_text) {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = string_value(value.attribute->values[0].text),
                };
            }
        }
        if (value.kind == Value::Kind::List && value.list) {
            if (name == "len" || name == "length") {
                return Flow{
                    .kind = Flow::Kind::Value,
                    .value = int_value(static_cast<std::int64_t>(value.list->size())),
                };
            }
        }
        diagnostics_.error(
            meta_eval_error,
            files_[unit],
            span,
            std::format("unknown reflection property `{}`", name)
        );
        failed_ = true;
        return Flow{};
    }

    if (const auto* call = std::get_if<front::MethodCallExpr>(&data)) {
        return eval_method_call(unit, id, *call, depth + 1);
    }

    if (const auto* block = std::get_if<front::BlockExpr>(&data)) {
        return eval_block(unit, *block, depth + 1);
    }

    if (const auto* ret = std::get_if<front::ReturnExpr>(&data)) {
        if (!ret->value.valid()) {
            return Flow{.kind = Flow::Kind::Return, .value = none_value()};
        }
        Flow value = eval_expr(unit, ret->value, depth + 1);
        if (value.kind == Flow::Kind::Value) {
            value.kind = Flow::Kind::Return;
        }
        return value;
    }

    if (const auto* for_loop = std::get_if<front::ForExpr>(&data)) {
        const Flow iterable = eval_expr(unit, for_loop->iterable, depth + 1);
        if (iterable.kind != Flow::Kind::Value || iterable.value.kind != Value::Kind::List ||
            !iterable.value.list) {
            diagnostics_.error(meta_eval_error, files_[unit], span, "generator `for` needs a list");
            failed_ = true;
            return Flow{};
        }
        for (const Value& item : *iterable.value.list) {
            bind_pattern(unit, for_loop->pattern, item);
            const Flow body = eval_expr(unit, for_loop->body, depth + 1);
            if (body.kind == Flow::Kind::Return) {
                return body;
            }
            if (body.kind == Flow::Kind::Fail) {
                return body;
            }
        }
        return Flow{.kind = Flow::Kind::Value, .value = none_value()};
    }

    if (const auto* if_expr = std::get_if<front::IfExpr>(&data)) {
        const Flow condition = eval_expr(unit, if_expr->condition, depth + 1);
        if (condition.kind != Flow::Kind::Value || condition.value.kind != Value::Kind::Bool) {
            diagnostics_.error(meta_eval_error, files_[unit], span, "generator `if` needs a bool");
            failed_ = true;
            return Flow{};
        }
        if (condition.value.boolean) {
            return eval_expr(unit, if_expr->then_branch, depth + 1);
        }
        if (if_expr->else_branch.valid()) {
            return eval_expr(unit, if_expr->else_branch, depth + 1);
        }
        return Flow{.kind = Flow::Kind::Value, .value = none_value()};
    }

    diagnostics_
        .error(meta_eval_error, files_[unit], span, "unsupported expression in generator body");
    failed_ = true;
    return Flow{};
}

Expander::Flow
Expander::eval_block(std::uint32_t unit, const front::BlockExpr& block, std::size_t depth) {
    const front::Ast& ast = asts_[unit];
    for (const front::StmtId statement : ast.stmt_lists[block.statements]) {
        const Flow flow = eval_statement(unit, statement, depth + 1);
        if (flow.kind == Flow::Kind::Return || flow.kind == Flow::Kind::Fail) {
            return flow;
        }
    }
    if (block.tail.valid()) {
        return eval_expr(unit, block.tail, depth + 1);
    }
    return Flow{.kind = Flow::Kind::Value, .value = none_value()};
}

Expander::Flow Expander::eval_statement(std::uint32_t unit, front::StmtId id, std::size_t depth) {
    const front::Ast& ast = asts_[unit];
    const front::Stmt& statement = ast.stmts[id];
    if (const auto* let = std::get_if<front::LetStmt>(&statement.data)) {
        const Flow init = eval_expr(unit, let->init, depth + 1);
        if (init.kind != Flow::Kind::Value) {
            return init;
        }
        bind_pattern(unit, let->pattern, init.value);
        return Flow{.kind = Flow::Kind::Value, .value = none_value()};
    }
    if (const auto* expr = std::get_if<front::ExprStmt>(&statement.data)) {
        return eval_expr(unit, expr->expr, depth + 1);
    }
    diagnostics_.error(
        meta_eval_error,
        files_[unit],
        statement.span,
        "unsupported statement in generator body"
    );
    failed_ = true;
    return Flow{};
}

} // namespace mosaic::meta
