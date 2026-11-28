#pragma once

#include <cstddef>
#include <string>

#include "ir/body.hpp"

namespace mosaic::bench {

struct MirStats {
    std::size_t bodies = 0;
    std::size_t blocks = 0;
    std::size_t statements = 0;
    std::size_t storage_dead = 0;
    std::size_t drops = 0;
    std::size_t obligation_events = 0;
};

[[nodiscard]] MirStats collect_mir_stats(const mir::Mir& mir);

[[nodiscard]] std::string render_mir_stats(const MirStats& stats);

}
