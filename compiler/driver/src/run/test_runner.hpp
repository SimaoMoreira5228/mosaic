#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace mosaic::driver {

int test_command(
    const std::vector<std::string>& paths,
    bool trace,
    std::string_view target,
    std::string_view sysroot,
    bool interp,
    bool list,
    int jobs,
    std::string_view filter
);

}
