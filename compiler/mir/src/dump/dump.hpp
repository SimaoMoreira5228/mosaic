#pragma once

#include <string>

#include "ir/body.hpp"
#include "ir/env.hpp"

namespace mosaic::mir {

[[nodiscard]] std::string dump(const Body& body, const Env& env);

[[nodiscard]] std::string dump(const Mir& mir, const Env& env);

}
