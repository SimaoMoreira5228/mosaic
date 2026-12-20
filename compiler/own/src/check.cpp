#include "check.hpp"

#include <span>
#include <string>

#include "analyze/analyzer.hpp"
#include "borrow_origin.hpp"
#include "validate/origin.hpp"
#include "validate/validate.hpp"

namespace mosaic::own {

namespace {

base::Span validation_span(const mir::Body& body, const ValidationError& error) {
    const mir::BasicBlock& block = body.blocks[error.block];
    const std::span<const mir::Statement> statements = body.statements_of(block);

    if (error.statement < statements.size()) {
        return statements[error.statement].span;
    }
    return block.terminator.span;
}

}

Outcome
check(const mir::Mir& mir, const mir::Env& env, base::Diagnostics& diagnostics, Options options) {
    Outcome outcome;
    const ViewStorageSummaries analysis_summaries = analysis_view_storage(mir, env);
    const ViewStorageSummaries validator_summaries = validator_view_storage(mir, env);
    if (options.report != nullptr) {
        options.report->bodies.clear();
        options.report->bodies.resize(mir.bodies.size());
    }

    Analyzer analyzer(env, diagnostics, &analysis_summaries);

    for (std::size_t index = 0; index < mir.bodies.size(); ++index) {
        const mir::Body& body = mir.bodies[index];
        if (body.has_errors) {
            continue;
        }

        ++outcome.bodies;
        analyzer.set_report(options.report, static_cast<std::uint32_t>(index));
        const bool clean = analyzer.run(body);
        if (!clean) {
            ++outcome.rejected;
            continue;
        }

        if (!options.validate) {
            continue;
        }

        for (const ValidationError& error :
             validate(body, env, analyzer.facts(), &validator_summaries)) {
            ++outcome.invalid;
            diagnostics.error(
                code::internal,
                env.package.units[body.unit].file,
                validation_span(body, error),
                "ownership validator rejected the analysis: " + error.message
            );
        }
    }
    return outcome;
}

std::string_view ownership_state_name(OwnershipState state) {
    switch (state) {
    case OwnershipState::Unknown:
        return "unknown";
    case OwnershipState::Uninitialized:
        return "uninitialized";
    case OwnershipState::Available:
        return "available";
    case OwnershipState::Moved:
        return "moved";
    case OwnershipState::MaybeMoved:
        return "maybe-moved";
    case OwnershipState::Consumed:
        return "consumed";
    }
    return "unknown";
}

}
