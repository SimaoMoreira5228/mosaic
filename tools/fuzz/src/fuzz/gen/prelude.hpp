#pragma once

#include <string>
#include <vector>

namespace mosaic::fuzz {

[[nodiscard]] std::vector<std::string>
prelude_lines(bool with_vec, bool with_pool, bool with_thread);

}
