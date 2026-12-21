#include "types/adt/copy.hpp"

#include <format>
#include <span>
#include <string_view>

#include "types/adt/linear.hpp"
#include "types/core/errors.hpp"

namespace mosaic::sema {

namespace {

constexpr std::size_t max_copy_depth = 32;

class CopyValidator {
  public:
    CopyValidator(const Resolved& resolved, const Package& package, const Typed& typed) :
        resolved_(resolved), package_(package), typed_(typed) {
    }

    [[nodiscard]] bool is_copy(TypeRef type, std::size_t depth) const {
        if (depth >= max_copy_depth) {
            return false;
        }

        const TypeNode node = typed_.types.node(type);
        switch (node.kind) {
        case TypeKind::String:
        case TypeKind::RefMut:
        case TypeKind::SliceMut:
        case TypeKind::Closure:
        case TypeKind::FnOnce:
            return false;
        case TypeKind::Array:
            return is_copy(TypeRef{node.a}, depth + 1);
        case TypeKind::Distinct:
            return is_copy(TypeRef{node.b}, depth + 1);
        case TypeKind::Param:
            return param_is_copy(node);
        case TypeKind::Adt:
            break;
        default:
            return true;
        }

        const DefId def = typed_.types.adt_def(type);
        if (typed_.prelude.is_structural_wrapper(def)) {
            for (const TypeRef arg : typed_.types.args(type)) {
                if (!is_copy(arg, depth + 1)) {
                    return false;
                }
            }
            return true;
        }

        for (const DefId copy : typed_.prelude.defs_of(InterfaceClass::Copy)) {
            if (typed_.sigs.conforms(def, copy)) {
                return true;
            }
        }
        return false;
    }

  private:
    [[nodiscard]] bool param_is_copy(const TypeNode& node) const {
        if (node.b == builtin_unit) {
            return true;
        }
        if (node.b >= package_.units.size()) {
            return false;
        }

        const front::Ast& ast = package_.ast(node.b);
        const front::List<front::GenericParam> one{.start = node.a, .count = 1};
        const front::GenericParam& param = ast.generic_params[one][0];

        for (const front::TypeId bound : ast.type_lists[param.bounds]) {
            if (node.b >= resolved_.units.size()) {
                continue;
            }
            const Resolution& resolution = resolved_.units[node.b].of(bound);
            if (resolution.kind != ResKind::Item && resolution.kind != ResKind::Builtin) {
                continue;
            }
            const DefId candidate{resolution.id};
            if (typed_.prelude.interface_of(candidate) == InterfaceClass::Copy) {
                return true;
            }
        }
        return false;
    }

    const Resolved& resolved_;
    const Package& package_;
    const Typed& typed_;
};

[[nodiscard]] bool adt_conforms_to_copy(const Typed& typed, DefId def) {
    for (const DefId copy : typed.prelude.defs_of(InterfaceClass::Copy)) {
        if (typed.sigs.conforms(def, copy)) {
            return true;
        }
    }
    return false;
}

}

void validate_copy_types(
    const Resolved& resolved,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const Typed& typed
) {
    CopyValidator validator(resolved, resolved.package, typed);
    const auto drop_symbol = interner.find("drop");

    for (const AdtInfo& info : typed.adts.all()) {
        if (!adt_conforms_to_copy(typed, info.def)) {
            continue;
        }
        if (adt_definition_is_linear(typed, info)) {
            continue;
        }

        const Def& def = resolved.package.defs[info.def];
        if (!def.item.valid()) {
            continue;
        }

        const front::Item& item = resolved.package.ast(def.unit).items[def.item];
        const base::FileId file = resolved.package.units[def.unit].file;
        const base::Span at = item.span;

        if (drop_symbol) {
            const DefId drop_method = resolved.package.members.find(info.def, *drop_symbol);
            if (drop_method.valid() && resolved.package.defs[drop_method].kind == DefKind::Method) {
                diagnostics.error(
                    type_error::copy,
                    file,
                    at,
                    "a `Copy` type cannot declare `drop`; copying and automatic release conflict"
                );
                continue;
            }
        }

        const auto check_payloads = [&](std::span<const Payload> payloads) {
            for (const Payload& payload : payloads) {
                if (validator.is_copy(payload.type, 0)) {
                    continue;
                }
                diagnostics.error(
                    type_error::copy,
                    file,
                    payload.span,
                    std::format(
                        "field `{}` of `{}` is not `Copy`; add `: Copy` to the field type or "
                        "remove `Copy` from the type",
                        interner.resolve(payload.name),
                        interner.resolve(def.name)
                    )
                );
            }
        };

        if (!info.is_enum) {
            check_payloads(typed.adts.fields(info));
            continue;
        }

        for (const VariantInfo& variant : typed.adts.variants_of(info)) {
            check_payloads(typed.adts.payload(variant));
        }
    }
}

}
