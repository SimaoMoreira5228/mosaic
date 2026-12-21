#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace mosaic::driver {

struct Compilation;

struct WatchOptions {
    int interval_ms = 200;
    bool trace = false;
    std::string target;
    std::string sysroot;
    int jobs = 0;
};

struct FileStamp {
    bool present = false;
    std::filesystem::file_time_type mtime{};
    std::uintmax_t size = 0;
};

FileStamp stamp_of(const std::string& path);

bool any_file_changed(const std::vector<std::string>& paths, std::vector<FileStamp>& stamps);

std::vector<FileStamp> stamps_of(const std::vector<std::string>& paths);

int watch_command(const std::vector<std::string>& paths, const WatchOptions& options);

}
