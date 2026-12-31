#include <cstdio>
#include "types/lower/lower.hpp"

#include <format>
#include <span>
#include <utility>
#include <variant>

#include "types/core/errors.hpp"
#include "types/lower/infer.hpp"

namespace mosaic::sema {

namespace {

constexpr TypeRef error_type = TypeTable::primitive(TypeKind::Error);

}

TypeLowerer::TypeLowerer(
    const Resolved& resolved,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    Typed& typed
) :
    resolved_(resolved), interner_(interner), diagnostics_(diagnostics), typed_(typed),
    consts_(resolved, interner) {
}

void TypeLowerer::error(
    std::uint32_t unit,
    base::Span span,
    std::string_view code,
    std::string message
) {
    diagnostics_.error(code, resolved_.package.units[unit].file, span, std::move(message));
}

void TypeLowerer::lower_all() {
    for (std::uint32_t unit = 0; unit < resolved_.package.units.size(); ++unit) {
        const front::Ast& ast = resolved_.package.ast(unit);
        const std::size_t count = ast.types.size();

        for (std::uint32_t i = 0; i < count; ++i) {
            static_cast<void>(lower(unit, front::TypeId{i}));
        }

        for (const front::GenericParam& param : ast.generic_params.storage()) {
            if (!param.is_const) {
                continue;
            }
            const TypeRef type = lower(unit, param.type);
            if (type != error_type && !is_integer(typed_.types.kind(type))) {
                error(
                    unit,
                    param.span,
                    type_error::array_length,
                    "a const generic parameter must have an integer type"
                );
            }
        }
    }
}

TypeRef TypeLowerer::lower(std::uint32_t unit, front::TypeId id) {
    if (!id.valid()) {
        return error_type;
    }

    const TypeRef known = typed_.units[unit].ast_types[id.value];
    if (known.valid()) {
        return known;
    }

    if (depth_ >= max_type_depth) {
        const base::Span span = resolved_.package.ast(unit).types[id].span;
        error(unit, span, type_error::depth, "type nesting is too deep");
        return error_type;
    }

    ++depth_;
    const TypeRef result = lower_node(unit, id);
    --depth_;

    typed_.units[unit].ast_types[id.value] = result;
    return result;
}

TypeRef TypeLowerer::lower_node(std::uint32_t unit, front::TypeId id) {
    const front::Type& type = resolved_.package.ast(unit).types[id];

    if (std::holds_alternative<front::PathType>(type.data)) {
        return lower_path(unit, id);
    }
    if (const auto* ref = std::get_if<front::RefType>(&type.data)) {
        return typed_.types.ref(lower(unit, ref->inner), ref->is_mut);
    }
    if (const auto* raw = std::get_if<front::RawType>(&type.data)) {
        return typed_.types.raw(lower(unit, raw->inner));
    }
    if (const auto* array = std::get_if<front::ArrayType>(&type.data)) {
        return lower_array(unit, *array);
    }
    if (const auto* fn = std::get_if<front::FnPtrType>(&type.data)) {
        return lower_fn(unit, *fn);
    }
    if (const auto* constant = std::get_if<front::ConstType>(&type.data)) {
        const front::Ast& owner = resolved_.package.ast(unit);
        const auto value = consts_.eval(unit, constant->value);
        if (value) {
            return typed_.types.constant(*value);
        }
        if (std::holds_alternative<front::NameExpr>(owner.exprs[constant->value].data)) {
            const Resolution& resolution = resolved_.units[unit].of(constant->value);
            if (resolution.kind == ResKind::GenericParam &&
                resolution.id < owner.generic_params.size() &&
                owner.generic_params.storage()[resolution.id].is_const) {
                return typed_.types.const_param(unit, resolution.id);
            }
        }
        const base::Span span = owner.exprs[constant->value].span;
        error(unit, span, type_error::array_length, "constant argument must be a constant integer");
        return error_type;
    }

    return error_type;
}

TypeRef TypeLowerer::lower_array(std::uint32_t unit, const front::ArrayType& array) {
    const TypeRef element = lower(unit, array.element);

    const auto length = consts_.eval(unit, array.length);
    if (length) {
        return typed_.types.array(element, *length);
    }

    const front::Ast& owner = resolved_.package.ast(unit);
    if (const auto* name = std::get_if<front::NameExpr>(&owner.exprs[array.length].data)) {
        const Resolution& resolution = resolved_.units[unit].of(array.length);
                if (resolution.kind == ResKind::GenericParam) {
            const auto& params = owner.generic_params;
                        if (resolution.id < params.size() && params.storage()[resolution.id].is_const) {
                return typed_.types.array_with_length(
                    element,
                    typed_.types.const_param(unit, resolution.id)
                );
            }
        }
        static_cast<void>(name);
    }

    const base::Span span = array.length.valid()
        ? owner.exprs[array.length].span
        : owner.types[array.element].span;
    error(unit, span, type_error::array_length, "array length must be a constant integer");
    return error_type;
}

TypeRef TypeLowerer::lower_fn(std::uint32_t unit, const front::FnPtrType& fn) {
    const front::Ast& ast = resolved_.package.ast(unit);
    const std::size_t mark = scratch_.size();

    for (const front::TypeId param : ast.type_lists[fn.params]) {
        scratch_.push_back(lower(unit, param));
    }

    const TypeRef ret = fn.ret.valid() ? lower(unit, fn.ret) : TypeTable::primitive(TypeKind::Void);
    const auto params = std::span<const TypeRef>(scratch_).subspan(mark);
    const TypeRef result =
        fn.is_once ? typed_.types.fn_once(params, ret) : typed_.types.fn(params, ret);

    scratch_.resize(mark);
    return result;
}

TypeRef TypeLowerer::lower_path(std::uint32_t unit, front::TypeId id) {
    const Resolution& resolution = resolved_.units[unit].of(id);

    switch (resolution.kind) {
    case ResKind::GenericParam: {
        const auto& params = resolved_.package.ast(unit).generic_params;
        if (resolution.id < params.size() && params.storage()[resolution.id].is_const) {
            return typed_.types.const_param(unit, resolution.id);
        }
        return typed_.types.param(unit, resolution.id);
    }
    case ResKind::SelfType:
        return self_type(DefId{resolution.id});
    case ResKind::Builtin:
        return lower_builtin(unit, id, DefId{resolution.id});
    case ResKind::Item:
        break;
    default:
        return error_type;
    }

    const DefId def{resolution.id};
    const Def& data = resolved_.package.defs[def];

    if (def.value < typed_.deprecations.size() && !typed_.deprecations[def.value].empty()) {
        diagnostics_.warning(
            type_error::deprecated,
            resolved_.package.units[unit].file,
            resolved_.package.ast(unit).types[id].span,
            std::format(
                "`{}` is deprecated: {}",
                interner_.resolve(data.name),
                typed_.deprecations[def.value]
            )
        );
    }

    if (data.kind == DefKind::Struct || data.kind == DefKind::Enum) {
        return lower_adt(unit, id, def);
    }
    if (data.kind == DefKind::Const) {
        const front::Ast& owner = resolved_.package.ast(data.unit);
        const auto& decl = std::get<front::ConstItem>(owner.items[data.item].data);
        const auto value = consts_.eval(data.unit, decl.value);
        if (!value) {
            error(
                unit,
                resolved_.package.ast(unit).types[id].span,
                type_error::array_length,
                "constant argument must be a constant integer"
            );
            return error_type;
        }
        return typed_.types.constant(*value);
    }
    if (data.kind != DefKind::TypeAlias) {
        return error_type;
    }

    const front::Ast& owner = resolved_.package.ast(data.unit);
    const auto& alias = std::get<front::TypeAliasItem>(owner.items[data.item].data);
    const TypeRef aliased = lower(data.unit, alias.aliased);

    if (!alias.is_distinct || aliased == error_type) {
        return aliased;
    }
    return typed_.types.distinct(def, aliased);
}

TypeRef TypeLowerer::lower_builtin(std::uint32_t unit, front::TypeId id, DefId def) {
    const TypeKind kind = typed_.prelude.kind_of(def);
    if (kind != TypeKind::Error) {
        return TypeTable::primitive(kind);
    }

    if (typed_.adts.find(def) != nullptr) {
        return lower_adt(unit, id, def);
    }

    const bool is_slice = def == typed_.prelude.slice || def == typed_.prelude.slice_mut;
    if (!is_slice) {
        return error_type;
    }

    const front::Ast& ast = resolved_.package.ast(unit);
    const auto& path = std::get<front::PathType>(ast.types[id].data);
    const auto args = ast.type_lists[path.generics];
    if (args.size() != 1) {
        error(
            unit,
            ast.types[id].span,
            type_error::generic_arity,
            std::format(
                "`{}` takes exactly 1 type argument",
                interner_.resolve(resolved_.package.defs[def].name)
            )
        );
        return error_type;
    }

    return typed_.types.slice(lower(unit, args[0]), def == typed_.prelude.slice_mut);
}

TypeRef TypeLowerer::lower_adt(std::uint32_t unit, front::TypeId id, DefId def) {
    const AdtInfo* info = typed_.adts.find(def);
    if (info == nullptr) {
        return error_type;
    }

    const front::Ast& ast = resolved_.package.ast(unit);
    const auto& path = std::get<front::PathType>(ast.types[id].data);
    const auto args = ast.type_lists[path.generics];

    if (args.size() != info->param_count) {
        error(
            unit,
            ast.types[id].span,
            type_error::generic_arity,
            std::format(
                "`{}` expects {} type argument(s), found {}",
                interner_.resolve(resolved_.package.defs[def].name),
                info->param_count,
                args.size()
            )
        );
        return error_type;
    }

    const std::size_t mark = scratch_.size();
    for (const front::TypeId arg : args) {
        scratch_.push_back(lower(unit, arg));
    }

    const TypeRef result = typed_.types.adt(def, std::span<const TypeRef>(scratch_).subspan(mark));
    scratch_.resize(mark);
    return result;
}

TypeRef TypeLowerer::params_adt(DefId def) {
    const AdtInfo* info = typed_.adts.find(def);
    if (info == nullptr) {
        return error_type;
    }

    const std::size_t mark = scratch_.size();
    for (std::uint32_t i = 0; i < info->param_count; ++i) {
        scratch_.push_back(typed_.types.param(info->unit, info->param_base + i));
    }

    const TypeRef result = typed_.types.adt(def, std::span<const TypeRef>(scratch_).subspan(mark));
    scratch_.resize(mark);
    return result;
}

TypeRef TypeLowerer::self_type(DefId owner) {
    if (!owner.valid()) {
        return error_type;
    }

    const Def& def = resolved_.package.defs[owner];

    switch (def.kind) {
    case DefKind::Struct:
    case DefKind::Enum:
        return params_adt(owner);
    case DefKind::Interface:
        return typed_.types.self_param(owner);
    case DefKind::Extend: {
        const front::Ast& ast = resolved_.package.ast(def.unit);
        const auto& extend = std::get<front::ExtendItem>(ast.items[def.item].data);
        return lower(def.unit, extend.target);
    }
    case DefKind::Builtin: {
        const TypeKind kind = typed_.prelude.kind_of(owner);
        if (kind != TypeKind::Error) {
            return TypeTable::primitive(kind);
        }
        return typed_.adts.find(owner) != nullptr ? params_adt(owner) : error_type;
    }
    default:
        return error_type;
    }
}

DefId TypeLowerer::bound_def(std::uint32_t unit, front::TypeId id) const {
    if (!id.valid()) {
        return DefId{};
    }

    const Resolution& resolution = resolved_.units[unit].of(id);

    if (resolution.kind == ResKind::Builtin) {
        const DefId def{resolution.id};
        const bool is_interface =
            builtin_kind(resolved_.package.defs[def]) == BuiltinKind::Interface;
        return is_interface ? def : DefId{};
    }

    if (resolution.kind != ResKind::Item) {
        return DefId{};
    }

    const DefId def{resolution.id};
    return resolved_.package.defs[def].kind == DefKind::Interface ? def : DefId{};
}

}
