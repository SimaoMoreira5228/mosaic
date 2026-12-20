#include "lsp/analysis/ownership.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>

#include "check.hpp"
#include "diagnostics.hpp"
#include "lower/lower.hpp"

namespace mosaic::lsp {

std::optional<own::OwnershipState> ownership_state_at(
    driver::Compilation& compilation,
    const UnitContext& context,
    std::uint32_t local_index,
    std::uint32_t offset
) {
    const std::optional<front::ItemId> owner = find_item(*context.ast, offset);
    if (!owner || owner->value >= context.resolution->bodies.size()) {
        return std::nullopt;
    }

    const sema::LocalRange range = context.resolution->bodies[owner->value];
    if (local_index < range.start || local_index >= range.start + range.count) {
        return std::nullopt;
    }
    const std::uint32_t mir_local = 1 + (local_index - range.start);

    base::Diagnostics diagnostics;
    const mir::Mir mir = mir::lower_package(
        compilation.resolved,
        compilation.typed,
        compilation.interner,
        diagnostics,
        compilation.sources
    );

    const mir::Env env{
        .package = compilation.resolved.package,
        .typed = compilation.typed,
        .interner = compilation.interner,
    };
    own::OwnershipReport report;
    static_cast<void>(own::check(mir, env, diagnostics, own::Options{.report = &report}));

    for (std::size_t index = 0; index < mir.bodies.size(); ++index) {
        const mir::Body& body = mir.bodies[index];
        if (body.unit != context.unit || body.item != *owner || index >= report.bodies.size()) {
            continue;
        }

        const own::OwnershipPoint* best = nullptr;
        for (const own::OwnershipPoint& point : report.bodies[index].points) {
            if (point.span.empty() || offset < point.span.start || offset >= point.span.end) {
                continue;
            }
            if (best == nullptr || point.span.length() < best->span.length()) {
                best = &point;
            }
        }
        if (best == nullptr) {
            std::uint32_t distance = ~std::uint32_t{0};
            for (const own::OwnershipPoint& point : report.bodies[index].points) {
                const std::uint32_t current = point.span.start > offset ? point.span.start - offset
                                                                        : offset - point.span.start;
                if (current < distance) {
                    distance = current;
                    best = &point;
                }
            }
        }
        if (best == nullptr || mir_local >= best->locals.size()) {
            return std::nullopt;
        }

        const own::OwnershipState state = best->locals[mir_local];
        if (state == own::OwnershipState::Unknown) {
            return std::nullopt;
        }
        return state;
    }
    return std::nullopt;
}

}
