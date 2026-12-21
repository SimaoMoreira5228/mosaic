#pragma once

#include <string_view>

#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/resolve.hpp"
#include "source_map.hpp"
#include "target.hpp"
#include "types/core/typed.hpp"

namespace mosaic::mir {

namespace lower_error {

inline constexpr std::string_view unsupported = "E-MIR-UNSUPPORTED";
inline constexpr std::string_view defer_control = "E-MIR-DEFER-CONTROL";
inline constexpr std::string_view depth = "E-MIR-DEPTH";

}

struct LowerContext {
    const sema::Resolved& resolved;
    const sema::Typed& typed;
    const base::Interner& interner;
    base::Diagnostics& diagnostics;
    const base::SourceMap& sources;
    base::Target target;
    base::Symbol drop_name;
    bool has_drop_types = false;
    bool has_linear_types = false;
    bool has_release_types = false;
    bool early_returns = false;
};

}
