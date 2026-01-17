#pragma once

#include <cstddef>
#include <string>

#include "bench/corpus/prng.hpp"

namespace mosaic::bench {

[[nodiscard]] std::string synthetic_module(Prng& prng, std::size_t index, std::size_t target_lines);

}
