#pragma once

#include <cstddef>

#include "diagnostics.hpp"
#include "ir/body.hpp"
#include "ir/env.hpp"

namespace mosaic::own {

struct Options {
    bool validate = false;
};

struct Outcome {
    std::size_t bodies = 0;
    std::size_t rejected = 0;
    std::size_t invalid = 0;
};

[[nodiscard]] Outcome
check(const mir::Mir& mir, const mir::Env& env, base::Diagnostics& diagnostics, Options options);

}
