#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mosaic::driver {

[[nodiscard]] std::optional<std::vector<std::string>> find_c_compiler(std::string_view explicit_cc);

[[nodiscard]] int run_process(const std::vector<std::string>& argv);

[[nodiscard]] std::optional<std::string> capture_process(const std::vector<std::string>& argv);

[[nodiscard]] std::vector<std::string> compile_command(
    const std::vector<std::string>& compiler,
    const std::string& source,
    const std::string& output,
    const std::string& standard,
    const std::vector<std::string>& flags
);

}
