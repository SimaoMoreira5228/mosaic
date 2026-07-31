#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

#include "ids.hpp"
#include "interner.hpp"
#include "types/adt/adt.hpp"
#include "types/core/table.hpp"
#include "types/core/typed.hpp"

namespace mosaic::mir {

struct StructTarget {
    sema::VariantRef variant;
    sema::DefId adt;
};

[[nodiscard]] StructTarget struct_target(
    const sema::Package& package,
    const sema::Typed& typed,
    const sema::Resolution& resolution
);

[[nodiscard]] std::optional<std::uint32_t>
field_index(std::span<const sema::Payload> payloads, base::Symbol name);

[[nodiscard]] const sema::AdtInfo*
adt_info_of(const sema::Typed& typed, const sema::TypeTable& types, sema::TypeRef type);

[[nodiscard]] std::span<const sema::Payload> payloads_of(
    const sema::Typed& typed,
    const sema::AdtInfo& info,
    bool is_variant,
    std::uint32_t variant
);

[[nodiscard]] sema::TypeRef instantiate_payload(
    sema::TypeTable& types,
    const sema::AdtInfo& info,
    sema::TypeRef adt_type,
    sema::TypeRef declared
);

[[nodiscard]] std::optional<std::uint32_t> find_variant(
    const sema::Typed& typed,
    sema::DefId adt,
    const base::Interner& interner,
    std::string_view name
);

}
