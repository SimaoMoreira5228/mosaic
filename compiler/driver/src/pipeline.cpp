#include "pipeline.hpp"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "c_imports.hpp"
#include "check/check.hpp"
#include "package/resolve.hpp"
#include "parser/parser.hpp"
#include "project/manifest.hpp"
#include "project/resolve.hpp"
#include "source_io.hpp"

namespace mosaic::driver {

std::vector<std::string> expand_paths(const std::vector<std::string>& paths) {
    std::vector<std::string> expanded;

    for (const std::string& path : paths) {
        std::error_code error;
        if (!std::filesystem::is_directory(path, error)) {
            expanded.push_back(path);
            continue;
        }

        std::vector<std::string> found;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(path, error)) {
            if (entry.is_regular_file() && entry.path().extension() == ".mos") {
                found.push_back(entry.path().string());
            }
        }

        std::ranges::sort(found);
        expanded.insert(expanded.end(), found.begin(), found.end());
    }
    return expanded;
}

std::optional<Project> current_project_or_report() {
    std::string error;
    std::optional<Project> project = mosaic::driver::current_project(error);
    if (!project) {
        std::cerr << "error: " << error << '\n';
    }
    return project;
}

namespace {

void load_c_config(Compilation& compilation) {
    if (compilation.set.files.empty()) {
        return;
    }

    const std::filesystem::path source =
        compilation.sources.file(compilation.set.files.front()).path();
    const std::optional<std::filesystem::path> manifest = find_project_manifest(source);
    if (!manifest) {
        return;
    }

    std::string error;
    const std::optional<Manifest> loaded = load_manifest(*manifest, error);
    if (!loaded) {
        return;
    }

    compilation.set.standard = loaded->c.standard;
    compilation.set.defines = loaded->c.defines;
    for (const std::string& directory : loaded->c.include_dirs) {
        compilation.set.include_dirs.push_back((loaded->root / directory).string());
    }
}

}

bool analyze(Compilation& compilation, const std::vector<std::string>& paths) {
    for (const std::string& path : paths) {
        const auto added = load_source(path, compilation.sources);
        if (!added) {
            return false;
        }

        compilation.set.files.push_back(*added);
        compilation.set.asts.push_back(
            mosaic::front::parse(
                *added,
                compilation.sources.file(*added).text(),
                compilation.interner,
                compilation.diagnostics
            )
        );
    }

    if (compilation.diagnostics.has_errors()) {
        return true;
    }

    load_std_imports(
        compilation.set,
        compilation.sources,
        compilation.interner,
        compilation.diagnostics
    );
    if (compilation.diagnostics.has_errors()) {
        return true;
    }

    load_c_config(compilation);
    load_c_imports(
        compilation.set,
        compilation.sources,
        compilation.interner,
        compilation.diagnostics
    );
    if (compilation.diagnostics.has_errors()) {
        return true;
    }

    std::vector<sema::Unit> units;
    units.reserve(compilation.set.asts.size());
    for (std::size_t i = 0; i < compilation.set.asts.size(); ++i) {
        units.push_back(
            sema::Unit{.file = compilation.set.files[i], .ast = &compilation.set.asts[i]}
        );
    }

    compilation.resolved = sema::resolve_package(
        units,
        compilation.sources,
        compilation.interner,
        compilation.diagnostics
    );
    if (compilation.diagnostics.has_errors()) {
        return true;
    }

    compilation.typed =
        sema::check_package(compilation.resolved, compilation.interner, compilation.diagnostics);
    return true;
}

void print_diagnostics(const Compilation& compilation) {
    for (const auto& diagnostic : compilation.diagnostics.all()) {
        std::cerr << base::render(diagnostic, compilation.sources);
    }
}

bool write_file(const std::string& path, const std::string& contents) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        return false;
    }

    stream << contents;
    return stream.good();
}

}
