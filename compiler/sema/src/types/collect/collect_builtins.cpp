#include "types/collect/collect_builtins.hpp"

#include <initializer_list>
#include <string_view>

#include "ast/tuple.hpp"

namespace mosaic::sema {

namespace {

struct BuiltinVariantSpec {
    std::string_view name;
    TypeRef payload;
};

base::Symbol
builtin_name(const Package& package, const base::Interner& interner, std::string_view text) {
    for (const auto& [symbol, def] : package.builtins.all()) {
        if (interner.resolve(symbol) == text) {
            return symbol;
        }
    }
    return {};
}

void add_builtin_enum(
    Typed& typed,
    const Package& package,
    const base::Interner& interner,
    DefId def,
    std::initializer_list<BuiltinVariantSpec> variants
) {
    AdtInfo* info = typed.adts.find(def);
    if (info == nullptr) {
        return;
    }

    info->first = static_cast<std::uint32_t>(typed.adts.variants.size());
    info->count = static_cast<std::uint32_t>(variants.size());

    for (const BuiltinVariantSpec& spec : variants) {
        const auto first = static_cast<std::uint32_t>(typed.adts.payloads.size());
        const bool has_payload = spec.payload.valid();
        if (has_payload) {
            typed.adts.payloads.push_back(Payload{.name = {}, .type = spec.payload, .span = {}});
        }

        typed.adts.variants.push_back(
            VariantInfo{
                .name = builtin_name(package, interner, spec.name),
                .kind = has_payload ? front::VariantKind::Tuple : front::VariantKind::Unit,
                .first = first,
                .count = has_payload ? 1U : 0U,
            }
        );
    }
}

}

namespace {

void add_builtin_tuple(Typed& typed, const base::Interner& interner, DefId def) {
    AdtInfo* info = typed.adts.find(def);
    if (info == nullptr) {
        return;
    }

    info->first = static_cast<std::uint32_t>(typed.adts.payloads.size());
    info->count = info->param_count;

    for (std::uint32_t index = 0; index < info->param_count; ++index) {
        const base::Symbol name =
            interner.find(front::tuple_field_name(index)).value_or(base::Symbol{});
        typed.adts.payloads.push_back(
            Payload{.name = name, .type = typed.types.param(builtin_unit, index), .span = {}}
        );
    }
}

}

void collect_builtin_variants(
    Typed& typed,
    const Package& package,
    const base::Interner& interner
) {
    struct Entry {
        std::string_view name;
        DefId adt;
        std::uint32_t index;
    };

    const Entry entries[] = {
        {"Some", typed.prelude.option, 0},
        {"None", typed.prelude.option, 1},
        {"Ok", typed.prelude.result, 0},
        {"Err", typed.prelude.result, 1},
    };

    for (const auto& [symbol, def] : package.builtins.all()) {
        const std::string_view name = interner.resolve(symbol);

        for (const Entry& entry : entries) {
            if (entry.name == name) {
                typed.adts.builtin_variants.push_back(
                    BuiltinVariant{
                        .def = def,
                        .target = VariantRef{.adt = entry.adt, .index = entry.index},
                    }
                );
            }
        }
    }
}

void collect_builtin_adts(Typed& typed, const Package& package, const base::Interner& interner) {
    const TypeRef first = typed.types.param(builtin_unit, 0);
    const TypeRef second = typed.types.param(builtin_unit, 1);

    add_builtin_enum(
        typed,
        package,
        interner,
        typed.prelude.option,
        {{"Some", first}, {"None", TypeRef{}}}
    );
    add_builtin_enum(
        typed,
        package,
        interner,
        typed.prelude.result,
        {{"Ok", first}, {"Err", second}}
    );

    for (const DefId tuple : typed.prelude.tuples) {
        if (tuple.valid()) {
            add_builtin_tuple(typed, interner, tuple);
        }
    }
}

}
