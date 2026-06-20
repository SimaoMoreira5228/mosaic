#include <format>
#include <string>

#include "check/body/checker.hpp"
#include "check/pattern/coverage.hpp"
#include "types/core/errors.hpp"

namespace mosaic::sema {

void BodyChecker::check_coverage(const front::MatchExpr& expr, TypeRef scrutinee, base::Span span) {
    const TypeNode node = types_.node(peel_references(scrutinee));
    if (node.kind == TypeKind::Error || node.kind == TypeKind::Param ||
        node.kind == TypeKind::SelfParam) {
        return;
    }
    if (node.kind == TypeKind::Infer && infer_.kind_of(node.a) == VarKind::General) {
        return;
    }

    const auto arms = ast().match_arms[expr.arms];
    const DefId enum_def = node.kind == TypeKind::Adt ? DefId{node.a} : DefId{};

    Coverage coverage(package_, ast(), res_, ctx_.typed);
    const CoverageReport report = coverage.analyze(arms, enum_def, node.kind == TypeKind::Bool);

    for (const std::uint32_t index : report.unreachable) {
        warning(
            type_error::unreachable_arm,
            arms[index].span,
            "unreachable match arm: earlier arms already cover every value"
        );
    }

    if (report.exhaustive) {
        return;
    }

    std::string missing;
    const auto add = [&](std::string_view name) {
        missing += missing.empty() ? "" : ", ";
        missing += std::format("`{}`", name);
    };

    for (const base::Symbol name : report.missing_variants) {
        add(text(name));
    }
    for (const std::uint32_t value : report.missing_bools) {
        add(value == 1 ? "true" : "false");
    }
    if (missing.empty()) {
        add("_");
    }

    error(
        type_error::nonexhaustive,
        span,
        std::format("non-exhaustive match: missing {}", missing)
    );
}

}
