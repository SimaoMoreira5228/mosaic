#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "ast/ast.hpp"
#include "package/package.hpp"
#include "resolve/resolution.hpp"
#include "types/core/typed.hpp"

namespace mosaic::sema {

struct CoverageReport {
    bool exhaustive = true;
    std::vector<base::Symbol> missing_variants;
    std::vector<std::uint32_t> missing_bools;
    std::vector<std::uint32_t> unreachable;
};

class Coverage {
  public:
    Coverage(
        const Package& package,
        const front::Ast& ast,
        const UnitResolution& resolution,
        const Typed& typed
    ) : package_(package), ast_(ast), resolution_(resolution), typed_(typed) {
    }

    [[nodiscard]] CoverageReport
    analyze(std::span<const front::MatchArm> arms, DefId enum_def, bool is_bool);

  private:
    enum class HeadKind : std::uint8_t {
        Wild,
        Variant,
        Bool,
        Literal,
        Struct,
        Or,
    };

    struct Head {
        HeadKind kind = HeadKind::Wild;
        std::uint32_t id = 0;
        std::uint64_t bits = 0;
        DefId adt;

        [[nodiscard]] static Head
        of(HeadKind kind, std::uint32_t id = 0, std::uint64_t bits = 0, DefId adt = DefId{}) {
            Head head;
            head.kind = kind;
            head.id = id;
            head.bits = bits;
            head.adt = adt;
            return head;
        }
    };

    using Row = std::vector<front::PatternId>;
    using Matrix = std::vector<Row>;

    [[nodiscard]] Head head_of(front::PatternId pattern) const;
    [[nodiscard]] static bool same(const Head& lhs, const Head& rhs);
    [[nodiscard]] std::span<const Payload> payload_of(const Head& head) const;
    [[nodiscard]] std::size_t arity_of(const Head& head) const;
    [[nodiscard]] Row expand(front::PatternId pattern, const Head& head) const;
    [[nodiscard]] Matrix flatten(const Matrix& rows) const;
    [[nodiscard]] Matrix specialize(const Matrix& rows, const Head& head) const;
    [[nodiscard]] bool useful(const Matrix& rows, const Row& query, std::size_t depth) const;
    [[nodiscard]] bool useful_ctor(const Matrix& rows, const Head& head) const;

    const Package& package_;
    const front::Ast& ast_;
    const UnitResolution& resolution_;
    const Typed& typed_;
};

}
