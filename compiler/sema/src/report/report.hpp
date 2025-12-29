#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>

#include "diagnostics.hpp"
#include "interner.hpp"
#include "source_map.hpp"
#include "span.hpp"

namespace mosaic::sema {

namespace resolve_error {

inline constexpr std::string_view duplicate = "E-RESOLVE-DUPLICATE";
inline constexpr std::string_view private_item = "E-RESOLVE-PRIVATE";
inline constexpr std::string_view unknown_module = "E-RESOLVE-UNKNOWN-MODULE";
inline constexpr std::string_view cycle = "E-RESOLVE-CYCLE";
inline constexpr std::string_view unresolved = "E-RESOLVE-UNRESOLVED";
inline constexpr std::string_view wrong_kind = "E-RESOLVE-WRONG-KIND";
inline constexpr std::string_view c_alias = "E-RESOLVE-C-ALIAS";
inline constexpr std::string_view depth = "E-RESOLVE-DEPTH";

}

struct Site {
    base::FileId file;
    base::Span span;
};

void report_duplicate(
    base::Diagnostics& diagnostics,
    std::string message,
    Site duplicate,
    Site first
);

[[nodiscard]] std::optional<base::Symbol> closest_name(
    std::string_view target,
    std::span<const base::Symbol> candidates,
    const base::Interner& interner
);

[[nodiscard]] std::string with_suggestion(
    std::string message,
    std::optional<base::Symbol> candidate,
    const base::Interner& interner
);

}
