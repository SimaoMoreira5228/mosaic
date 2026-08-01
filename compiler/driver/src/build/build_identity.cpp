#include "build/build_identity.hpp"

#include <filesystem>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>

#include <cstdint>
#include <vector>
#endif

namespace mosaic::driver {

namespace {

std::filesystem::path executable_path() {
#ifdef _WIN32
    char buffer[MAX_PATH];
    const DWORD length = GetModuleFileNameA(nullptr, buffer, MAX_PATH);
    if (length == 0 || length == MAX_PATH) {
        return {};
    }
    return std::filesystem::path(buffer, buffer + length);
#elif defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);

    std::vector<char> buffer(size);
    if (_NSGetExecutablePath(buffer.data(), &size) != 0) {
        return {};
    }
    return std::filesystem::path(buffer.data());
#else
    std::error_code error;
    return std::filesystem::read_symlink("/proc/self/exe", error);
#endif
}

std::string measure_build_identity() {
    const std::filesystem::path path = executable_path();
    if (path.empty()) {
        return "unknown";
    }

    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(path, error);
    if (error) {
        return "unknown";
    }

    const auto modified = std::filesystem::last_write_time(path, error);
    if (error) {
        return "unknown";
    }

    return std::to_string(size) + ":" + std::to_string(modified.time_since_epoch().count());
}

}

const std::string& compiler_build_identity() {
    static const std::string identity = measure_build_identity();
    return identity;
}

}
