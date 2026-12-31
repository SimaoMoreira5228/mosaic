#include "toolchain/paths.hpp"

#include <cstdlib>
#include <filesystem>
#include <system_error>

#ifdef _WIN32
#include <windows.h>
#endif

#ifndef MOSAIC_DEFAULT_SYSROOT_ROOT
#define MOSAIC_DEFAULT_SYSROOT_ROOT ""
#endif

namespace mosaic::driver {

namespace {

std::filesystem::path executable_directory() {
#ifdef _WIN32
    wchar_t buffer[32768];
    const DWORD length = GetModuleFileNameW(nullptr, buffer, 32768);
    if (length == 0 || length >= 32768) {
        return {};
    }
    return std::filesystem::path(buffer, buffer + length).parent_path();
#elif defined(__APPLE__)
    std::error_code error;
    return std::filesystem::current_path(error);
#else
    std::error_code error;
    return std::filesystem::read_symlink("/proc/self/exe", error).parent_path();
#endif
}

std::filesystem::path cache_sysroot_root() {
    const char* xdg = std::getenv("XDG_CACHE_HOME");
    if (xdg != nullptr && *xdg != '\0') {
        return std::filesystem::path(xdg) / "mosaic" / "sysroots";
    }

    const char* home = std::getenv("HOME");
#ifdef _WIN32
    if (home == nullptr || *home == '\0') {
        home = std::getenv("USERPROFILE");
    }
#endif
    if (home == nullptr || *home == '\0') {
        return {};
    }
    return std::filesystem::path(home) / ".cache" / "mosaic" / "sysroots";
}

bool directory_exists(const std::filesystem::path& path) {
    std::error_code error;
    return std::filesystem::is_directory(path, error);
}

}

std::optional<std::filesystem::path> user_cache_root() {
    const char* override = std::getenv("MOSAIC_CACHE_DIR");
    if (override != nullptr && *override != '\0') {
        return std::filesystem::path(override);
    }

    const char* xdg = std::getenv("XDG_CACHE_HOME");
    if (xdg != nullptr && *xdg != '\0') {
        return std::filesystem::path(xdg) / "mosaic";
    }

    const char* home = std::getenv("HOME");
#ifdef _WIN32
    if (home == nullptr || *home == '\0') {
        home = std::getenv("USERPROFILE");
    }
#endif
    if (home == nullptr || *home == '\0') {
        return std::nullopt;
    }
    return std::filesystem::path(home) / ".cache" / "mosaic";
}

std::filesystem::path toolchain_sysroot_root() {
    const char* configured = std::getenv("MOSAIC_SYSROOT_ROOT");
    if (configured != nullptr && *configured != '\0') {
        return configured;
    }

    const std::filesystem::path installed =
        executable_directory() / ".." / "share" / "mosaic" / "sysroots";
    if (directory_exists(installed)) {
        return installed.lexically_normal();
    }

    const std::filesystem::path cached = cache_sysroot_root();
    if (!cached.empty() && directory_exists(cached)) {
        return cached;
    }

    if (!std::string_view(MOSAIC_DEFAULT_SYSROOT_ROOT).empty()) {
        return MOSAIC_DEFAULT_SYSROOT_ROOT;
    }
    return installed.lexically_normal();
}

std::optional<std::filesystem::path> bundled_sysroot(const base::Target& target) {
    const std::filesystem::path root = toolchain_sysroot_root();
    for (const std::string& name : {target.name(), std::string(target.clang_triple())}) {
        const std::filesystem::path candidate = root / name;
        if (directory_exists(candidate / "include") ||
            directory_exists(candidate / "usr" / "include") ||
            directory_exists(candidate / "System" / "Library" / "Frameworks")) {
            return candidate;
        }
    }
    return std::nullopt;
}

std::string resolve_sysroot(std::string_view target, std::string_view explicit_sysroot) {
    if (!explicit_sysroot.empty()) {
        return std::string(explicit_sysroot);
    }

    if (target.empty()) {
        return {};
    }

    const auto parsed = base::Target::parse(target);
    if (!parsed) {
        return {};
    }

    const auto directory = bundled_sysroot(*parsed);
    if (directory) {
        return directory->string();
    }
    return {};
}

}
