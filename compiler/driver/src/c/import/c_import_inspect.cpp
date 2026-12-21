#include "c/import/c_import_inspect.hpp"

#include <filesystem>
#include <format>
#include <iostream>
#include <optional>
#include <string_view>

#include "importer.hpp"
#include "project/deps/resolve.hpp"
#include "project/package/manifest.hpp"
#include "run/pipeline.hpp"
#include "toolchain.hpp"

namespace mosaic::driver {

namespace {

std::string module_name(std::string_view alias) {
    std::string name;
    for (const char character : alias) {
        const bool word = (character >= '0' && character <= '9') ||
            (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
            character == '_';
        name.push_back(word ? character : '_');
    }
    return name.empty() ? "inspect" : name;
}

const CLibrary* find_library(const Manifest& manifest, std::string_view name) {
    for (const CLibrary& library : manifest.c_libraries) {
        if (library.name == name) {
            return &library;
        }
        for (const std::string& header : library.headers) {
            if (header == name) {
                return &library;
            }
        }
    }
    return nullptr;
}

}

int inspect_c_import_command(const std::vector<std::string>& arguments) {
    std::string target;
    std::string sysroot;
    std::string strip_prefix;
    std::string name;

    for (std::size_t index = 0; index < arguments.size(); ++index) {
        const std::string_view argument = arguments[index];
        if (argument == "--target" && index + 1 < arguments.size()) {
            target = arguments[++index];
        } else if (argument.starts_with("--target=")) {
            target = std::string(argument.substr(9));
        } else if (argument == "--sysroot" && index + 1 < arguments.size()) {
            sysroot = arguments[++index];
        } else if (argument.starts_with("--sysroot=")) {
            sysroot = std::string(argument.substr(10));
        } else if (argument == "--strip-prefix" && index + 1 < arguments.size()) {
            strip_prefix = arguments[++index];
        } else if (argument.starts_with("--strip-prefix=")) {
            strip_prefix = std::string(argument.substr(15));
        } else if (argument.starts_with("-")) {
            std::cerr << "error: unknown c-import inspect argument `" << argument << "`\n";
            return exit_usage;
        } else if (name.empty()) {
            name = argument;
        } else {
            std::cerr << "error: c-import inspect takes one library or header name\n";
            return exit_usage;
        }
    }

    if (name.empty()) {
        std::cerr << "error: c-import inspect needs a `[c.*]` name or header\n";
        return exit_usage;
    }

    const std::optional<std::filesystem::path> manifest_path =
        find_project_manifest(std::filesystem::current_path());
    if (!manifest_path) {
        std::cerr << "error: no mosaic.toml found\n";
        return exit_failure;
    }

    std::string error;
    const std::optional<Manifest> manifest = load_manifest(*manifest_path, error);
    if (!manifest) {
        std::cerr << "error: " << error << '\n';
        return exit_failure;
    }

    const CLibrary* library = find_library(*manifest, name);
    if (library == nullptr) {
        std::cerr << "error: no `[c.*]` entry named `" << name << "`\n";
        return exit_failure;
    }
    if (library->headers.empty()) {
        std::cerr << "error: the `[c.*]` entry `" << library->name << "` has no headers\n";
        return exit_failure;
    }

    std::vector<std::string> include_dirs;
    include_dirs.reserve(library->include_dirs.size() + 1);
    for (const std::string& directory : library->include_dirs) {
        include_dirs.push_back((manifest->root / directory).string());
    }
    include_dirs.push_back(manifest->root.string());

    bool first = true;
    for (const std::string& header : library->headers) {
        const std::optional<c_import::Generated> generated = c_import::generate(
            header,
            module_name(library->name),
            include_dirs,
            library->defines,
            library->standard,
            target,
            sysroot,
            toolchain::info().resource_dir,
            strip_prefix,
            error
        );
        if (!generated) {
            std::cerr << "error: " << header << ": " << error << '\n';
            return exit_failure;
        }

        if (!first) {
            std::cout << '\n';
        }
        first = false;
        std::cout << generated->module;
    }

    return exit_ok;
}

}
