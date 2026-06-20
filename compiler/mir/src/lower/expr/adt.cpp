#include "lower/expr/adt.hpp"

#include <vector>

#include "types/lower/subst.hpp"

namespace mosaic::mir {

const sema::AdtInfo*
adt_info_of(const sema::Typed& typed, const sema::TypeTable& types, sema::TypeRef type) {
    if (!type.valid() || types.kind(type) != sema::TypeKind::Adt) {
        return nullptr;
    }
    return typed.adts.find(types.adt_def(type));
}

std::span<const sema::Payload> payloads_of(
    const sema::Typed& typed,
    const sema::AdtInfo& info,
    bool is_variant,
    std::uint32_t variant
) {
    if (!is_variant) {
        return typed.adts.fields(info);
    }

    const auto variants = typed.adts.variants_of(info);
    if (variant >= variants.size()) {
        return {};
    }
    return typed.adts.payload(variants[variant]);
}

sema::TypeRef instantiate_payload(
    sema::TypeTable& types,
    const sema::AdtInfo& info,
    sema::TypeRef adt_type,
    sema::TypeRef declared
) {
    if (info.param_count == 0) {
        return declared;
    }

    const auto args = types.args(adt_type);
    const std::vector<sema::TypeRef> copy(args.begin(), args.end());

    sema::Substitution subst(types);
    subst.add(info.unit, info.param_base, copy);
    return subst.apply(declared);
}

std::optional<std::uint32_t> find_variant(
    const sema::Typed& typed,
    sema::DefId adt,
    const base::Interner& interner,
    std::string_view name
) {
    const sema::AdtInfo* info = typed.adts.find(adt);
    if (info == nullptr || !info->is_enum) {
        return std::nullopt;
    }

    std::uint32_t index = 0;
    for (const sema::VariantInfo& variant : typed.adts.variants_of(*info)) {
        if (interner.resolve(variant.name) == name) {
            return index;
        }
        ++index;
    }
    return std::nullopt;
}

}
