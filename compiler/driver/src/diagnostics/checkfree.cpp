#include "diagnostics/checkfree.hpp"

#include <algorithm>
#include <format>
#include <iostream>
#include <string_view>
#include <variant>

#include "types/core/errors.hpp"
#include "types/core/typed.hpp"

namespace mosaic::driver {

namespace {

const char* check_name(mir::TrapKind kind) {
    switch (kind) {
    case mir::TrapKind::BoundsCheck:
        return "bounds check";
    case mir::TrapKind::SliceRange:
        return "slice check";
    default:
        return nullptr;
    }
}

template <typename Visit> void for_each_check(const mir::Body& body, Visit&& visit) {
    for (const mir::BasicBlock& block : body.blocks) {
        const auto* branch = std::get_if<mir::Branch>(&block.terminator.data);
        if (branch == nullptr) {
            continue;
        }

        for (const mir::BlockId target : {branch->then_block, branch->else_block}) {
            if (target.value >= body.blocks.size()) {
                continue;
            }

            const auto* trap = std::get_if<mir::Trap>(&body.block(target).terminator.data);
            if (trap == nullptr || check_name(trap->kind) == nullptr) {
                continue;
            }
            visit(*trap, block.terminator.span);
        }
    }
}

}

std::uint32_t remaining_check_count(const mir::Body& body) {
    std::uint32_t count = 0;
    for_each_check(body, [&count](const mir::Trap&, base::Span) {
        ++count;
    });
    return count;
}

std::vector<CheckSite> remaining_checks(const mir::Mir& mir, const mir::Env& env) {
    std::vector<CheckSite> sites;

    for (const mir::Body& body : mir.bodies) {
        if (!body.def.valid() || body.unit >= env.package.units.size()) {
            continue;
        }

        for_each_check(body, [&](const mir::Trap& trap, base::Span span) {
            sites.push_back(
                CheckSite{
                    .function = std::string(env.interner.resolve(body.name)),
                    .file = env.package.units[body.unit].file,
                    .def = body.def,
                    .span = span,
                    .kind = check_name(trap.kind),
                }
            );
        });
    }
    return sites;
}

void report_remaining_checks(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources
) {
    for (const CheckSite& site : remaining_checks(mir, env)) {
        const base::SourceFile& file = sources.file(site.file);
        const base::LineColumn where = file.line_column(site.span.start);
        std::cout << file.path() << ':' << where.line << ':' << where.byte_column << ": "
                  << site.kind << " in " << site.function << '\n';
    }
}

void enforce_checkfree(const mir::Mir& mir, const mir::Env& env, base::Diagnostics& diagnostics) {
    std::vector<sema::DefId> reported;

    for (const CheckSite& site : remaining_checks(mir, env)) {
        const sema::FnSig* sig = env.typed.sigs.fn(site.def);
        if (sig == nullptr || !sig->checkfree) {
            continue;
        }
        if (std::ranges::find(reported, site.def) != reported.end()) {
            continue;
        }
        reported.push_back(site.def);

        diagnostics.error(
            sema::type_error::checkfree,
            site.file,
            site.span,
            std::format(
                "`{}` is marked `@checkfree` but still contains a {}",
                site.function,
                site.kind
            )
        );
    }
}

}
