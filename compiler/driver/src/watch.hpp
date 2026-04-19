#pragma once

#include <string>
#include <vector>

namespace mosaic::driver {

struct WatchOptions {
    int interval_ms = 200;
    bool trace = false;
    std::string target;
    std::string sysroot;
};

int watch_command(const std::vector<std::string>& paths, const WatchOptions& options);

}
