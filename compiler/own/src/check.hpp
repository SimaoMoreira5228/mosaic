#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "diagnostics.hpp"
#include "ir/body.hpp"
#include "ir/env.hpp"
#include "span.hpp"

namespace mosaic::own {

enum class OwnershipState : std::uint8_t {
    Unknown,
    Uninitialized,
    Available,
    Moved,
    MaybeMoved,
    Consumed,
};

[[nodiscard]] std::string_view ownership_state_name(OwnershipState state);

struct OwnershipPoint {
    base::Span span;
    std::vector<OwnershipState> locals;
};

struct BodyOwnership {
    std::vector<OwnershipPoint> points;
};

struct OwnershipReport {
    std::vector<BodyOwnership> bodies;
};

struct Options {
    bool validate = false;
    OwnershipReport* report = nullptr;
};

struct Outcome {
    std::size_t bodies = 0;
    std::size_t rejected = 0;
    std::size_t invalid = 0;
};

[[nodiscard]] Outcome
check(const mir::Mir& mir, const mir::Env& env, base::Diagnostics& diagnostics, Options options);

}
