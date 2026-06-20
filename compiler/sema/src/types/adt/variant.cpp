#include "types/adt/variant.hpp"

namespace mosaic::sema {

VariantRef variant_of(const Package& package, const AdtTable& adts, DefId def) {
    if (!def.valid()) {
        return VariantRef{};
    }

    const Def& data = package.defs[def];
    if (data.kind == DefKind::Variant) {
        return VariantRef{.adt = data.parent, .index = data.index};
    }

    for (const BuiltinVariant& builtin : adts.builtin_variants) {
        if (builtin.def == def) {
            return builtin.target;
        }
    }

    return VariantRef{};
}

}
