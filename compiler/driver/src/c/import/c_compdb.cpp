#include "c/import/c_compdb.hpp"

#include <filesystem>
#include <format>
#include <iostream>
#include <optional>
#include <sstream>
#include <string_view>

#include "build/compiler.hpp"
#include "project/deps/resolve.hpp"
#include "project/package/manifest.hpp"
#include "run/pipeline.hpp"

namespace mosaic::driver {

namespace {

std::string json_string(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 2);
    out.push_back('"');

    for (const char character : text) {
        switch (character) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default: {
            const auto byte = static_cast<unsigned char>(character);
            if (byte < 0x20) {
                out += std::format("\\u{:04x}", byte);
            } else {
                out.push_back(character);
            }
        }
        }
    }

    out.push_back('"');
    return out;
}

std::string argument_list(const std::vector<std::string>& arguments) {
    std::string out = "[";
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        if (i > 0) {
            out += ", ";
        }
        out += json_string(arguments[i]);
    }
    out += ']';
    return out;
}

}

int compdb_command(const std::vector<std::string>& arguments) {
    std::string output = "compile_commands.json";
    std::string target;
    std::string sysroot;

    for (std::size_t i = 0; i < arguments.size(); ++i) {
        if (arguments[i] == "-o" && i + 1 < arguments.size()) {
            output = arguments[++i];
        } else if (arguments[i] == "--target" && i + 1 < arguments.size()) {
            target = arguments[++i];
        } else if (arguments[i].starts_with("--target=")) {
            target = arguments[i].substr(9);
        } else if (arguments[i] == "--sysroot" && i + 1 < arguments.size()) {
            sysroot = arguments[++i];
        } else if (arguments[i].starts_with("--sysroot=")) {
            sysroot = arguments[i].substr(10);
        } else {
            std::cerr << "error: unknown c-import compdb argument `" << arguments[i] << "`\n";
            return exit_usage;
        }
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

    const std::optional<std::vector<std::string>> compiler = find_c_compiler("");
    if (!compiler) {
        std::cerr << "error: no C compiler found (set $CC or install cc, clang or gcc)\n";
        return exit_failure;
    }

    std::ostringstream json;
    json << "[\n";

    bool first = true;
    for (const CLibrary& library : manifest->c_libraries) {
        for (const std::string& source : library.sources) {
            std::vector<std::string> command = *compiler;
            command.push_back("-std=" + library.standard);
            if (!target.empty()) {
                command.push_back("--target=" + target);
            }
            if (!sysroot.empty()) {
                command.push_back("--sysroot=" + sysroot);
            }
            for (const std::string& flag : library.flags) {
                command.push_back(flag);
            }
            for (const std::string& define : library.defines) {
                command.push_back("-D" + define);
            }
            for (const std::string& directory : library.include_dirs) {
                command.push_back("-I" + (manifest->root / directory).string());
            }

            const std::string path = (manifest->root / source).string();
            command.emplace_back("-c");
            command.push_back(path);

            if (!first) {
                json << ",\n";
            }
            first = false;

            json << "  {\n";
            json << "    \"directory\": " << json_string(manifest->root.string()) << ",\n";
            json << "    \"file\": " << json_string(path) << ",\n";
            json << "    \"arguments\": " << argument_list(command) << "\n";
            json << "  }";
        }
    }

    json << "\n]\n";

    if (!write_file(output, json.str())) {
        std::cerr << "error: cannot write " << output << '\n';
        return exit_failure;
    }
    return exit_ok;
}

}
