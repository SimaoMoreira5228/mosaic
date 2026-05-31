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
#include "types/adt.hpp"
#include "types/closure.hpp"
#include "types/prelude.hpp"
#include "types/sig.hpp"
#include "types/table.hpp"

namespace mosaic::sema {

struct UnitTypes {
    std::vector<TypeRef> exprs;
    std::vector<TypeRef> patterns;
    std::vector<TypeRef> locals;
    std::vector<TypeRef> ast_types;
    std::vector<std::uint32_t> members;
    std::vector<DefId> methods;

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
