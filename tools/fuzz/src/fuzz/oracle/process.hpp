#pragma once

#include <chrono>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace mosaic::fuzz {

struct ProcessSpec {
    explicit ProcessSpec(std::vector<std::string> command) : arguments(std::move(command)) {
    }

    std::vector<std::string> arguments;
    std::vector<std::string> environment;
    std::chrono::milliseconds timeout{20000};
    std::uint64_t address_space_limit = 0;
};

struct ProcessResult {
    int exit_code = -1;
    int signal = 0;
    bool timed_out = false;
    bool spawn_failed = false;
    std::string out;
    std::string err;
};

[[nodiscard]] ProcessResult run_process(const ProcessSpec& spec);

}
