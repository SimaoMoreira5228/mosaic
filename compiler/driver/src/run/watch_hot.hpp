#pragma once

#include <string>
#include <vector>

#include "run/watch.hpp"

namespace mosaic::driver {

struct Compilation;

[[nodiscard]] bool declares_state(const Compilation& compilation);

int watch_hot(
    const std::vector<std::string>& paths,
    const WatchOptions& options,
    const Compilation& compilation
);

}
