#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "ast/ids.hpp"
#include "ids.hpp"
#include "interner.hpp"
#include "package/package.hpp"
#include "types/adt/adt.hpp"
#include "types/core/closure.hpp"
#include "types/core/prelude.hpp"
#include "types/core/sig.hpp"
#include "types/core/table.hpp"

namespace mosaic::sema {

struct UnitTypes {
    std::vector<TypeRef> exprs;
    std::vector<TypeRef> patterns;
    std::vector<TypeRef> locals;
    std::vector<TypeRef> ast_types;
    std::vector<std::uint32_t> members;
    std::vector<DefId> methods;
    std::vector<std::uint8_t> linear_params;
    std::vector<std::uint8_t> view_bounds;

    void prepare(const front::Ast& ast, std::size_t local_count);

    [[nodiscard]] TypeRef of(front::ExprId id) const {
        return exprs[id.value];
    }

    [[nodiscard]] TypeRef of(front::PatternId id) const {
        return patterns[id.value];
    }

    [[nodiscard]] TypeRef of(front::TypeId id) const {
        return ast_types[id.value];
    }
};

struct Typed {
    TypeTable types;
    Prelude prelude;
    AdtTable adts;
    Signatures sigs;
    ClosureTable closures;
    std::vector<UnitTypes> units;
    std::vector<std::string_view> deprecations;
};

[[nodiscard]] std::string
type_name(const Typed& typed, const Package& package, const base::Interner& interner, TypeRef type);

}
