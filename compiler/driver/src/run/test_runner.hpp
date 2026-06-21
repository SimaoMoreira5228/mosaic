#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace mosaic::driver {

enum class TestFormat : std::uint8_t {
    Human,
    Json,
};

int test_command(
    const std::vector<std::string>& paths,
    bool trace,
    std::string_view target,
    std::string_view sysroot,
    bool interp,
    bool list,
    int jobs,
    std::string_view filter,
    TestFormat format
);

}
