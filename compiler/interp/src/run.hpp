#pragma once

#include <cstdint>
#include <ostream>

#include "ir/body.hpp"
#include "ir/env.hpp"
#include "source_map.hpp"

namespace mosaic::interp {

inline constexpr int exit_trap = 134;
inline constexpr int exit_fault = 70;
inline constexpr int exit_main_error = 1;

inline constexpr std::uint64_t default_stack_limit = std::uint64_t{64} << 20U;

struct Options {
    bool trace = false;
    bool paranoid = false;
    std::uint64_t step_limit = 0;
    std::uint64_t stack_limit = default_stack_limit;
};

struct Streams {
    std::ostream& out;
    std::ostream& err;
};

enum class Halt : std::uint8_t {
    Exited,
    Trapped,
    Faulted,
};

struct Outcome {
    Halt halt = Halt::Exited;
    int exit_code = 0;
    std::uint64_t steps = 0;
    std::uint64_t user_drops = 0;
};

[[nodiscard]] Outcome run_main(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources,
    const Options& options,
    const Streams& streams
);

[[nodiscard]] Outcome run_body(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources,
    std::uint32_t body,
    const Options& options,
    const Streams& streams
);

}
