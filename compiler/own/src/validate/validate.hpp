#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "facts.hpp"
#include "ir/body.hpp"
#include "types/core/typed.hpp"

namespace mosaic::own {

struct ValidationError {
    std::uint32_t block = 0;
    std::uint32_t statement = 0;
    std::string message;
};

[[nodiscard]] std::vector<ValidationError>
validate(const mir::Body& body, const sema::Typed& typed, const Facts& facts);

}
