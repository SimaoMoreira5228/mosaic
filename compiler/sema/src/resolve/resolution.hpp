#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <vector>

#include "ast/ast.hpp"
#include "ast/ids.hpp"
#include "interner.hpp"
#include "span.hpp"

namespace mosaic::sema {

enum class ResKind : std::uint8_t {
    Unresolved,
    Local,
    GenericParam,
    Field,
    Item,
    Builtin,
    Module,
    CNamespace,
    CMember,
    SelfType,
};

struct Resolution {
    static constexpr std::uint32_t none = std::numeric_limits<std::uint32_t>::max();

    ResKind kind = ResKind::Unresolved;
    std::uint32_t id = none;
    std::uint32_t aux = none;

    [[nodiscard]] constexpr bool resolved() const {
        return kind != ResKind::Unresolved;
    }

    auto operator<=>(const Resolution&) const = default;
};

enum class LocalKind : std::uint8_t {
    Binding,
    Param,
    Receiver,
    ClosureParam,
    ImplicitIt,
};

struct LocalDef {
    base::Symbol name;
    base::Span span;
    LocalKind kind = LocalKind::Binding;
    bool is_mut = false;
    base::Span name_span{};
};

struct LocalRange {
    std::uint32_t start = 0;
    std::uint32_t count = 0;
};

struct ClosureScope {
    front::ExprId expr;
    std::uint32_t first = 0;
    std::uint32_t end = 0;
};

struct UnitResolution {
    std::vector<Resolution> exprs;
    std::vector<Resolution> types;
    std::vector<Resolution> patterns;
    std::vector<Resolution> field_inits;
    std::vector<Resolution> field_patterns;
    std::vector<LocalDef> locals;
    std::vector<LocalRange> bodies;
    std::vector<ClosureScope> closures;

    void prepare(const front::Ast& ast);

    [[nodiscard]] const Resolution& of(front::ExprId id) const {
        return exprs[id.value];
    }

    [[nodiscard]] const Resolution& of(front::TypeId id) const {
        return types[id.value];
    }

    [[nodiscard]] const Resolution& of(front::PatternId id) const {
        return patterns[id.value];
    }

    [[nodiscard]] const ClosureScope* closure_scope(front::ExprId expr) const;

    void sort_closures();

    [[nodiscard]] std::span<const LocalDef> locals_of(front::ItemId owner) const {
        const LocalRange range = bodies[owner.value];
        return std::span<const LocalDef>(locals).subspan(range.start, range.count);
    }
};

}
