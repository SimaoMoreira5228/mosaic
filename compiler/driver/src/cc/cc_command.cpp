#include "cc/cc_command.hpp"

#include <filesystem>
#include <iostream>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <vector>

#include "target.hpp"
#include "toolchain.hpp"
#include "toolchain/paths.hpp"

namespace mosaic::driver {

namespace {

bool is_source(std::string_view path) {
    return path.ends_with(".c") || path.ends_with(".i");
}

bool takes_value(std::string_view flag) {
    return flag == "-I" || flag == "-D" || flag == "-U" || flag == "-L" || flag == "-l" ||
        flag == "-x" || flag == "-include" || flag == "-isystem";
}

bool is_link_flag(std::string_view flag) {
    return flag == "-shared" || flag == "-static" || flag == "-pie" || flag == "-no-pie" ||
        flag == "-rdynamic" || flag == "-s" || flag == "-lm" || flag == "-pthread" ||
        flag.starts_with("-Wl,");
}

std::string replace_extension(const std::string& path, std::string_view extension) {
    std::filesystem::path result(path);
    result.replace_extension(extension);
    return result.string();
}

}

int cc_command(const std::vector<std::string>& arguments) {
    if (arguments.size() == 1 && arguments.front() == "--version") {
        const mosaic::toolchain::ToolchainInfo& toolchain = mosaic::toolchain::info();
        std::cout << "mosaic cc (embedded llvm/clang " << toolchain.version << ", " << toolchain.id
                  << ")\n";
        return 0;
    }

    std::vector<std::string> compile_flags;
    std::vector<std::string> link_flags;
    std::vector<std::string> inputs;
    std::string output;
    std::string target;
    std::string sysroot;
    bool compile_only = false;
    bool shared = false;

    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];

        if (argument == "-c") {
            compile_only = true;
            continue;
        }

        if (argument == "-shared") {
            shared = true;
            compile_flags.push_back(argument);
            link_flags.push_back(argument);
            continue;
        }

        if (argument == "-g") {
            compile_flags.push_back(argument);
            link_flags.push_back(argument);
            continue;
        }

        if (argument == "-o") {
            if (i + 1 >= arguments.size()) {
                std::cerr << "error: -o needs a value\n";
                return 2;
            }
            output = arguments[++i];
            continue;
        }

        if (argument == "--target" || argument == "--sysroot") {
            if (i + 1 >= arguments.size()) {
                std::cerr << "error: " << argument << " needs a value\n";
                return 2;
            }

            const std::string value = arguments[++i];
            if (argument == "--target") {
                target = value;
            } else {
                sysroot = value;
            }
            continue;
        }

        if (argument.starts_with("--target=")) {
            target = argument.substr(9);
            continue;
        }

        if (argument.starts_with("--sysroot=")) {
            sysroot = argument.substr(10);
            continue;
        }

        if (takes_value(argument) && i + 1 < arguments.size()) {
            const std::string value = arguments[++i];
            const std::string joined = argument + value;
            compile_flags.push_back(joined);

            if (argument == "-L" || argument == "-l") {
                link_flags.push_back(joined);
            }
            continue;
        }

        if (!argument.empty() && argument.front() == '-') {
            compile_flags.push_back(argument);
            if (is_link_flag(argument)) {
                link_flags.push_back(argument);
            }
            continue;
        }

        inputs.push_back(argument);
    }

    if (inputs.empty()) {
        std::cerr << "error: mosaic cc needs at least one input\n";
        return 2;
    }

    std::string normalized_target;
    std::optional<base::Target> parsed_target;
    if (!target.empty()) {
        parsed_target = base::Target::parse(target);
        if (!parsed_target) {
            std::cerr << "error: unknown target '" << target << "'\n";
            return 2;
        }
        normalized_target = parsed_target->clang_triple();
        compile_flags.push_back("--target=" + normalized_target);
        if (parsed_target->os == base::TargetOs::Darwin && parsed_target->min_version) {
            compile_flags.push_back("-mmacosx-version-min=" + parsed_target->min_version->text());
            link_flags.push_back("-mmacosx-version-min=" + parsed_target->min_version->text());
        }
    }

    const std::string resolved_sysroot = resolve_sysroot(target, sysroot);
    if (parsed_target &&
        (parsed_target->libc == base::TargetLibc::Musl ||
         parsed_target->libc == base::TargetLibc::Mingw) &&
        resolved_sysroot.empty()) {
        std::cerr << "error: no bundled sysroot for target '" << parsed_target->name()
                  << "'; set MOSAIC_SYSROOT_ROOT or pass --sysroot\n";
        return 2;
    }
    if (!resolved_sysroot.empty()) {
        compile_flags.push_back("--sysroot=" + resolved_sysroot);
    }

    if (compile_only) {
        if (!output.empty() && inputs.size() > 1) {
            std::cerr << "error: -c with -o requires one source input\n";
            return 2;
        }

        for (const std::string& input : inputs) {
            if (!is_source(input)) {
                std::cerr << "error: cannot compile '" << input << "' with -c\n";
                return 2;
            }

            const std::string object = output.empty() ? replace_extension(input, ".o") : output;
            std::vector<std::string> compile_args = compile_flags;
            compile_args.emplace_back("-c");
            compile_args.push_back(input);
            compile_args.emplace_back("-o");
            compile_args.push_back(object);

            const mosaic::toolchain::CompileResult result =
                mosaic::toolchain::compile(compile_args);
            if (!result.ok) {
                std::cerr << result.diagnostics;
                return 1;
            }
        }
        return 0;
    }

    std::error_code error;
    std::random_device entropy;
    const std::filesystem::path scratch = std::filesystem::temp_directory_path(error) /
        ("mosaic-cc-" + std::to_string(entropy()) + std::to_string(entropy()));
    std::filesystem::create_directories(scratch, error);
    if (error) {
        std::cerr << "error: cannot create a temporary directory\n";
        return 1;
    }

    std::vector<std::string> objects;
    std::size_t object_index = 0;
    for (const std::string& input : inputs) {
        if (!is_source(input)) {
            objects.push_back(input);
            continue;
        }

        const std::filesystem::path object = scratch / std::to_string(object_index++);
        const std::string object_path = replace_extension(object.string(), ".o");

        std::vector<std::string> compile_args = compile_flags;
        if (shared) {
            compile_args.emplace_back("-fPIC");
        }
        compile_args.emplace_back("-c");
        compile_args.push_back(input);
        compile_args.emplace_back("-o");
        compile_args.push_back(object_path);

        const mosaic::toolchain::CompileResult result = mosaic::toolchain::compile(compile_args);
        if (!result.ok) {
            std::cerr << result.diagnostics;
            std::filesystem::remove_all(scratch, error);
            return 1;
        }
        objects.push_back(object_path);
    }

    const std::string target_output = output.empty() ? std::string("a.out") : output;
    const mosaic::toolchain::LinkResult result = mosaic::toolchain::link(
        mosaic::toolchain::LinkRequest{
            .output = target_output,
            .objects = std::move(objects),
            .flags = std::move(link_flags),
            .target = normalized_target,
            .sysroot = resolved_sysroot,
        }
    );
    std::filesystem::remove_all(scratch, error);

    if (!result.ok) {
        std::cerr << result.diagnostics;
        return 1;
    }
    return 0;
}

}
