#include "report/report.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

namespace mosaic::sema {

namespace {

std::uint32_t edit_distance(std::string_view lhs, std::string_view rhs) {
    std::vector<std::uint32_t> previous(rhs.size() + 1);
    std::vector<std::uint32_t> current(rhs.size() + 1);

    for (std::size_t j = 0; j <= rhs.size(); ++j) {
        previous[j] = static_cast<std::uint32_t>(j);
    }

    for (std::size_t i = 1; i <= lhs.size(); ++i) {
        current[0] = static_cast<std::uint32_t>(i);

        for (std::size_t j = 1; j <= rhs.size(); ++j) {
            const std::uint32_t substitution =
                previous[j - 1] + (lhs[i - 1] == rhs[j - 1] ? 0U : 1U);
            current[j] = std::min({previous[j] + 1, current[j - 1] + 1, substitution});
        }

        std::swap(previous, current);
    }

    return previous[rhs.size()];
}

}

void report_duplicate(
    base::Diagnostics& diagnostics,
    std::string message,
    Site duplicate,
    Site first
) {
    diagnostics.error(resolve_error::duplicate, duplicate.file, duplicate.span, std::move(message));
    diagnostics.note(resolve_error::duplicate, first.file, first.span, "first defined here");
}

std::optional<base::Symbol> closest_name(
    std::string_view target,
    std::span<const base::Symbol> candidates,
    const base::Interner& interner
) {
    const auto limit = static_cast<std::uint32_t>(std::max<std::size_t>(1, target.size() / 3));

    std::optional<base::Symbol> best;
    std::uint32_t best_distance = limit + 1;

    for (const base::Symbol candidate : candidates) {
        const std::string_view text = interner.resolve(candidate);
        if (text == target) {
            continue;
        }

        const std::uint32_t distance = edit_distance(target, text);
        if (distance < best_distance) {
            best = candidate;
            best_distance = distance;
        }
    }

    return best;
}

std::string with_suggestion(
    std::string message,
    std::optional<base::Symbol> candidate,
    const base::Interner& interner
) {
    if (!candidate) {
        return message;
    }

    message += "; did you mean `";
    message += interner.resolve(*candidate);
    message += "`?";
    return message;
}

}
