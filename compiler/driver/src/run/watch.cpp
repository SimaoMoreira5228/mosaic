#include "run/watch.hpp"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "build/type_hash.hpp"
#include "run/pipeline.hpp"
#include "run/watch_hot.hpp"

namespace mosaic::driver {

FileStamp stamp_of(const std::string& path) {
    std::error_code error;
    FileStamp stamp;
    stamp.mtime = std::filesystem::last_write_time(path, error);
    if (error) {
        return stamp;
    }

    stamp.size = std::filesystem::file_size(path, error);
    if (error) {
        return stamp;
    }

    stamp.present = true;
    return stamp;
}

bool any_file_changed(const std::vector<std::string>& paths, std::vector<FileStamp>& stamps) {
    bool changed = false;
    for (std::size_t i = 0; i < paths.size(); ++i) {
        FileStamp current = stamp_of(paths[i]);
        if (current.present != stamps[i].present || current.mtime != stamps[i].mtime ||
            current.size != stamps[i].size) {
            changed = true;
        }
        stamps[i] = current;
    }
    return changed;
}

std::vector<FileStamp> stamps_of(const std::vector<std::string>& paths) {
    std::vector<FileStamp> stamps;
    stamps.reserve(paths.size());
    for (const std::string& path : paths) {
        stamps.push_back(stamp_of(path));
    }
    return stamps;
}

namespace {

struct AnalysisPass {
    Compilation compilation;
    std::vector<TypeLayoutHash> layouts;
    bool analyzed = false;
    bool clean = false;
};

AnalysisPass analyze_pass(const std::vector<std::string>& paths, const WatchOptions& options) {
    AnalysisPass pass;
    pass.compilation.target = options.target;
    pass.compilation.sysroot = options.sysroot;
    pass.compilation.jobs = options.jobs;
    pass.analyzed = analyze(pass.compilation, paths);
    pass.clean = pass.analyzed && !pass.compilation.diagnostics.has_errors();
    if (pass.clean) {
        pass.layouts = layout_hashes(pass.compilation);
    }
    return pass;
}

}

int watch_command(const std::vector<std::string>& paths, const WatchOptions& options) {
    std::vector<FileStamp> stamps = stamps_of(paths);

    AnalysisPass pass = analyze_pass(paths, options);
    if (declares_state(pass.compilation)) {
        return watch_hot(paths, options, pass.compilation);
    }

    std::cout << std::unitbuf;
    std::cout << "watching " << paths.size() << " file(s)\n";

    std::vector<TypeLayoutHash> layouts = std::move(pass.layouts);
    if (pass.analyzed) {
        static_cast<void>(run_program(pass.compilation, options.trace));
    }

    const std::chrono::milliseconds interval(options.interval_ms);
    while (true) {
        std::this_thread::sleep_for(interval);
        if (!any_file_changed(paths, stamps)) {
            continue;
        }

        pass = analyze_pass(paths, options);
        if (declares_state(pass.compilation)) {
            return watch_hot(paths, options, pass.compilation);
        }
        if (pass.clean) {
            for (const std::string& message : changed_layouts(layouts, pass.layouts)) {
                std::cout << "note: " << message << "; restarting\n";
            }
            layouts = std::move(pass.layouts);
        }
        if (pass.analyzed) {
            static_cast<void>(run_program(pass.compilation, options.trace));
        }
    }
}

}
