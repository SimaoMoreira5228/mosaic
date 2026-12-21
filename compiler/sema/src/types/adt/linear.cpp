#include "types/adt/linear.hpp"

#include <algorithm>
#include <span>

#include "types/core/errors.hpp"

namespace mosaic::sema {

namespace {

constexpr std::size_t max_linear_depth = 16;

struct Scope {
    const AdtInfo* info = nullptr;
    std::span<const TypeRef> args;
    const Scope* outer = nullptr;
};

class Classifier {
  public:
    Classifier(const Typed& typed, const TypeTable& types) : typed_(typed), types_(types) {
    }

    [[nodiscard]] bool type_is_linear(TypeRef type, const Scope* scope, std::size_t depth) const {
        if (depth >= max_linear_depth) {
            return false;
        }

        switch (types_.kind(type)) {
        case TypeKind::Param:
            return param_is_linear(type, scope, depth);
        case TypeKind::Array:
            return type_is_linear(types_.element(type), scope, depth + 1);
        case TypeKind::Distinct:
            return type_is_linear(types_.underlying(type), scope, depth + 1);
        case TypeKind::Adt:
            return adt_is_linear(type, scope, depth);
        case TypeKind::Closure:
            return closure_is_linear(types_.node(type).a, scope, depth + 1);
        default:
            return false;
        }
    }

    [[nodiscard]] bool definition_is_linear(const AdtInfo& info, std::size_t depth) const {
        if (info.is_linear) {
            return true;
        }
        if (info.is_union || depth >= max_linear_depth) {
            return false;
        }

        const Scope scope{.info = &info, .args = {}, .outer = nullptr};
        return payloads_are_linear(info, &scope, depth);
    }

  private:
    [[nodiscard]] bool param_is_linear(TypeRef type, const Scope* scope, std::size_t depth) const {
        const TypeNode node = types_.node(type);
        if (scope == nullptr) {
            return declared_linear(node);
        }

        const AdtInfo& info = *scope->info;
        const bool ours = node.b == info.unit && node.a >= info.param_base &&
            node.a < info.param_base + info.param_count;
        const std::size_t index = node.a - info.param_base;
        if (!ours || index >= scope->args.size()) {
            return declared_linear(node);
        }
        return type_is_linear(scope->args[index], scope->outer, depth + 1);
    }

    [[nodiscard]] bool declared_linear(const TypeNode& node) const {
        const bool known =
            node.b < typed_.units.size() && node.a < typed_.units[node.b].linear_params.size();
        return known && typed_.units[node.b].linear_params[node.a] != 0;
    }

    [[nodiscard]] bool
    closure_is_linear(std::uint32_t id, const Scope* scope, std::size_t depth) const {
        const ClosureInfo& info = typed_.closures.info(id);
        if (!info.consumes_captures()) {
            return false;
        }

        for (const Capture& capture : typed_.closures.captures_of(info)) {
            if (type_is_linear(capture.type, scope, depth)) {
                return true;
            }
        }
        return false;
    }

    [[nodiscard]] bool adt_is_linear(TypeRef type, const Scope* scope, std::size_t depth) const {
        const DefId def = types_.adt_def(type);

        if (typed_.prelude.is_structural_wrapper(def)) {
            return std::ranges::any_of(types_.args(type), [&](TypeRef arg) {
                return type_is_linear(arg, scope, depth + 1);
            });
        }

        const AdtInfo* info = typed_.adts.find(def);
        if (info == nullptr || info->is_union) {
            return false;
        }
        if (info->is_linear) {
            return true;
        }

        const Scope inner{.info = info, .args = types_.args(type), .outer = scope};
        return payloads_are_linear(*info, &inner, depth);
    }

    [[nodiscard]] bool
    payloads_are_linear(const AdtInfo& info, const Scope* scope, std::size_t depth) const {
        const auto any_linear = [&](std::span<const Payload> payloads) {
            return std::ranges::any_of(payloads, [&](const Payload& payload) {
                return type_is_linear(payload.type, scope, depth + 1);
            });
        };

        if (!info.is_enum) {
            return any_linear(typed_.adts.fields(info));
        }

        return std::ranges::any_of(typed_.adts.variants_of(info), [&](const VariantInfo& variant) {
            return any_linear(typed_.adts.payload(variant));
        });
    }

    const Typed& typed_;
    const TypeTable& types_;
};

const front::Item& item_of(const Package& package, const Def& def) {
    return package.ast(def.unit).items[def.item];
}

bool conforms_to_copy(const Typed& typed, DefId def) {
    return std::ranges::any_of(typed.prelude.defs_of(InterfaceClass::Copy), [&](DefId interface) {
        return typed.sigs.conforms(def, interface);
    });
}

}

void apply_linear_attribute(
    const Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const Def& def,
    AdtInfo* info
) {
    const front::Ast& ast = package.ast(def.unit);
    const base::FileId file = package.units[def.unit].file;

    for (const front::Attr& attr : ast.attrs[item_of(package, def).attrs]) {
        if (interner.resolve(attr.name) != "linear") {
            continue;
        }

        if (!ast.expr_lists[attr.args].empty()) {
            diagnostics.error(type_error::linear, file, attr.span, "`@linear` takes no arguments");
            continue;
        }

        if (info == nullptr) {
            continue;
        }

        if (info->is_union) {
            diagnostics.error(
                type_error::linear,
                file,
                attr.span,
                "`@linear` is not supported on `@repr(union)` structs"
            );
            continue;
        }

        info->is_linear = true;
    }
}

void mark_linear_params(
    const Resolved& resolved,
    const TypeLowerer& lowerer,
    base::Diagnostics& diagnostics,
    Typed& typed
) {
    for (std::uint32_t unit = 0; unit < resolved.package.units.size(); ++unit) {
        const front::Ast& ast = resolved.package.ast(unit);
        std::vector<std::uint8_t>& linear_params = typed.units[unit].linear_params;

        for (std::uint32_t index = 0; index < ast.generic_params.size(); ++index) {
            const front::List<front::GenericParam> one{.start = index, .count = 1};
            const front::GenericParam& param = ast.generic_params[one][0];

            bool copy = false;
            for (const front::TypeId bound : ast.type_lists[param.bounds]) {
                const InterfaceClass kind =
                    typed.prelude.interface_of(lowerer.bound_def(unit, bound));
                copy = copy || kind == InterfaceClass::Copy;
                if (kind == InterfaceClass::Linear) {
                    linear_params[index] = 1;
                }
            }

            if (copy && linear_params[index] != 0) {
                diagnostics.error(
                    type_error::bound,
                    resolved.package.units[unit].file,
                    param.span,
                    "a type parameter cannot be both `Linear` and `Copy`"
                );
                linear_params[index] = 0;
            }
        }
    }
}

void validate_linear_types(
    const Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const Typed& typed
) {
    const Classifier classifier(typed, typed.types);
    const auto drop = interner.find("drop");

    for (const AdtInfo& info : typed.adts.all()) {
        const Def& def = package.defs[info.def];
        if (!def.item.valid() || !classifier.definition_is_linear(info, 0)) {
            continue;
        }

        const base::FileId file = package.units[def.unit].file;
        const base::Span at = item_of(package, def).span;

        if (conforms_to_copy(typed, info.def)) {
            diagnostics.error(
                type_error::linear,
                file,
                at,
                info.is_linear ? "a `@linear` type cannot be `Copy`"
                               : "a type that contains a linear value cannot be `Copy`"
            );
        }

        const DefId method = drop ? package.members.find(info.def, *drop) : DefId{};
        if (info.is_linear && method.valid() && package.defs[method].kind == DefKind::Method) {
            diagnostics.error(
                type_error::linear,
                file,
                package.defs[method].span,
                "a `@linear` type cannot declare `drop`; consume it with an explicit function "
                "such as `close(self)` instead"
            );
        }
    }
}

bool is_linear_type(const Typed& typed, const TypeTable& types, TypeRef type) {
    return Classifier(typed, types).type_is_linear(type, nullptr, 0);
}

bool adt_definition_is_linear(const Typed& typed, const AdtInfo& info) {
    return Classifier(typed, typed.types).definition_is_linear(info, 0);
}

bool has_linear_types(const Typed& typed) {
    const auto is_marked = [](std::uint8_t flag) {
        return flag != 0;
    };
    const auto declares_linear_param = [&](const UnitTypes& unit) {
        return std::ranges::any_of(unit.linear_params, is_marked);
    };
    const auto is_linear_adt = [](const AdtInfo& info) {
        return info.is_linear;
    };

    if (std::ranges::any_of(typed.adts.all(), is_linear_adt)) {
        return true;
    }
    return std::ranges::any_of(typed.units, declares_linear_param);
}

}
