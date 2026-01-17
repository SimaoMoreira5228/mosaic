#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "ir/body.hpp"
#include "ir/env.hpp"

namespace mosaic::mir {

struct VerifyError {
    BlockId block;
    std::uint32_t statement = 0;
    std::string message;
};

[[nodiscard]] std::vector<VerifyError> verify(const Body& body, const Env& env);

[[nodiscard]] std::vector<VerifyError> verify(const Mir& mir, const Env& env);

[[nodiscard]] std::string render(const VerifyError& error, const Body& body, const Env& env);

}
