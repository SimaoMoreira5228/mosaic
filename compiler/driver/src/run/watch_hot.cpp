#include "run/watch_hot.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <format>
#include <iostream>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "c/backend/c_backend.hpp"
#include "run/pipeline.hpp"
#include "run/watch.hpp"

#if defined(__unix__) || defined(__APPLE__)
#include <dlfcn.h>
#endif

namespace mosaic::driver {

bool declares_state(const Compilation& compilation) {
    for (const sema::AdtInfo& info : compilation.typed.adts.all()) {
        if (info.is_state) {
            return true;
        }
    }
    return false;
}

#if defined(__unix__) || defined(__APPLE__)

namespace {

using state_size_fn = std::uint64_t (*)();
using state_string_fn = const char* (*)();
using state_init_fn = void (*)(void*);
using reload_fn = std::int32_t (*)(void*);

struct HotLibrary {
    void* handle = nullptr;
    state_size_fn state_size = nullptr;
    state_string_fn state_type = nullptr;
    state_string_fn state_hash = nullptr;
    state_init_fn state_init = nullptr;
    reload_fn reload = nullptr;

    HotLibrary() = default;
    HotLibrary(const HotLibrary&) = delete;
    HotLibrary& operator=(const HotLibrary&) = delete;
    HotLibrary(HotLibrary&&) = delete;
    HotLibrary& operator=(HotLibrary&&) = delete;

    ~HotLibrary() {
        close();
    }

    void close() {
        if (handle != nullptr) {
            dlclose(handle);
            handle = nullptr;
        }
    }

    template <typename Fn> bool resolve(const char* name, Fn* target) {
        dlerror();
        void* found = dlsym(handle, name);
        const char* reason = dlerror();
        if (reason != nullptr || found == nullptr) {
            return false;
        }
        static_assert(sizeof(Fn) == sizeof(found));
        *target = reinterpret_cast<Fn>(found);
        return true;
    }

    bool open(const std::string& path, std::string& error) {
        handle = dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
        if (handle == nullptr) {
            const char* reason = dlerror();
            error = "cannot open " + path + ": " + (reason != nullptr ? reason : "unknown error");
            return false;
        }

        if (!resolve("mosaic_state_size", &state_size) ||
            !resolve("mosaic_state_type", &state_type) ||
            !resolve("mosaic_state_hash", &state_hash) ||
            !resolve("mosaic_state_init", &state_init)) {
            error = path + " does not export the @state ABI";
            close();
            return false;
        }

        if (!resolve("mosaic_reload", &reload)) {
            error = path +
                " does not export mosaic_reload; add `@export(\"mosaic_reload\") pub fn "
                "reload(state: &mut <State>) -> i32` to the package";
            close();
            return false;
        }
        return true;
    }
};

bool build_shared_library(
    const std::vector<std::string>& paths,
    const WatchOptions& options,
    const std::string& output
) {
    CArguments arguments;
    arguments.paths = paths;
    arguments.output = output;
    arguments.library = true;
    arguments.shared = true;
    arguments.target = options.target;
    arguments.sysroot = options.sysroot;
    arguments.jobs = options.jobs;
    return build_command(arguments) == exit_ok;
}

std::filesystem::path make_scratch_directory() {
    std::error_code error;
    const std::filesystem::path base = std::filesystem::temp_directory_path(error);
    if (error) {
        return {};
    }

    std::random_device entropy;
    std::filesystem::path scratch = base / std::format("mosaic-hot-{}{}", entropy(), entropy());
    std::filesystem::create_directories(scratch, error);
    if (error) {
        return {};
    }
    return scratch;
}

enum class Install : std::uint8_t {
    Done,
    Retry,
    Fatal,
};

}

int watch_hot(
    const std::vector<std::string>& paths,
    const WatchOptions& options,
    const Compilation& compilation
) {
    std::cout << std::unitbuf;
    std::cout << "hot watching " << paths.size() << " file(s)\n";

    std::vector<FileStamp> stamps = stamps_of(paths);

    const std::filesystem::path scratch = make_scratch_directory();
    if (scratch.empty()) {
        std::cerr << "error: cannot create the hot-reload scratch directory\n";
        return exit_failure;
    }

    HotLibrary library;
    std::vector<std::byte> state;
    std::uint64_t allocated_size = 0;
    std::string allocated_hash;
    std::size_t build_index = 0;

    const auto install = [&]() -> Install {
        const std::string output = (scratch / std::format("lib{}.so", build_index)).string();
        ++build_index;

        if (!build_shared_library(paths, options, output)) {
            std::cerr << "error: the hot-reload build failed; keeping the previous module\n";
            return Install::Retry;
        }

        HotLibrary next;
        std::string load_error;
        if (!next.open(output, load_error)) {
            std::cerr << "error: " << load_error << '\n';
            return Install::Fatal;
        }

        const std::uint64_t size = next.state_size();
        if (size == 0) {
            std::cerr << "error: mosaic_state_size returned zero\n";
            return Install::Fatal;
        }

        const std::string_view type = next.state_type();
        const std::string_view hash = next.state_hash();
        if (state.empty()) {
            state.assign(static_cast<std::size_t>(size), std::byte{0});
            next.state_init(state.data());
            allocated_size = size;
            allocated_hash = hash;
        } else if (size != allocated_size || hash != allocated_hash) {
            std::cout << "restart: type " << type << " changed layout\n";
            state.assign(static_cast<std::size_t>(size), std::byte{0});
            next.state_init(state.data());
            allocated_size = size;
            allocated_hash = hash;
        }

        library.close();
        library.handle = next.handle;
        library.state_size = next.state_size;
        library.state_type = next.state_type;
        library.state_hash = next.state_hash;
        library.state_init = next.state_init;
        library.reload = next.reload;
        next.handle = nullptr;

        const std::int32_t status = library.reload(state.data());
        std::fflush(stdout);
        if (status != 0) {
            std::cerr << "error: mosaic_reload returned " << status << '\n';
        }
        return Install::Done;
    };

    if (compilation.diagnostics.has_errors()) {
        print_diagnostics(compilation);
    } else if (install() == Install::Fatal) {
        return exit_failure;
    }

    const std::chrono::milliseconds interval(options.interval_ms);
    while (true) {
        std::this_thread::sleep_for(interval);
        if (!any_file_changed(paths, stamps)) {
            continue;
        }

        Compilation next_compilation;
        next_compilation.target = options.target;
        next_compilation.sysroot = options.sysroot;
        next_compilation.jobs = options.jobs;
        if (!analyze(next_compilation, paths)) {
            std::cerr << "error: cannot read the watched sources\n";
            continue;
        }
        if (next_compilation.diagnostics.has_errors()) {
            print_diagnostics(next_compilation);
            continue;
        }
        if (!declares_state(next_compilation)) {
            std::cerr << "error: the package no longer declares a @state struct; keeping the "
                         "previous module\n";
            continue;
        }
        if (install() == Install::Fatal) {
            return exit_failure;
        }
    }
}

#else

int watch_hot(const std::vector<std::string>&, const WatchOptions&, const Compilation&) {
    std::cerr << "error: hot reload needs dlopen, which this platform does not provide\n";
    return exit_failure;
}

#endif

}
