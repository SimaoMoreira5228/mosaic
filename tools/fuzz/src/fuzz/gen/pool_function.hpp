#pragma once

#include <string>
#include <vector>

#include "fuzz/gen/emitter.hpp"
#include "fuzz/gen/rng.hpp"
#include "fuzz/gen/state.hpp"

namespace mosaic::fuzz {

[[nodiscard]] std::vector<std::string> pool_imports();

[[nodiscard]] bool emit_pool_function(
    Rng& rng,
    Emitter& out,
    ProgramState& program,
    const std::string& name,
    int misuse_percent
);

}
