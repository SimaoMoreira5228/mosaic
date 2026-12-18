#include "audit/audit_command.hpp"

#include <iostream>
#include <string>
#include <vector>

#include "audit.hpp"

namespace mosaic::driver {

int audit_command(const std::vector<std::string>& arguments, std::ostream& output) {
    bool json = false;
    std::vector<std::string> paths;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const std::string& argument = arguments[i];
        if (argument == "--format=json") {
            json = true;
        } else if (argument == "--format=human") {
            json = false;
        } else if (argument == "--format" && i + 1 < arguments.size()) {
            const std::string& value = arguments[++i];
            if (value == "json") {
                json = true;
            } else if (value == "human") {
                json = false;
            } else {
                std::cerr << "error: unsupported audit format '" << value << "'\n";
                return 2;
            }
        } else if (argument.starts_with("--format=")) {
            std::cerr << "error: unsupported audit format '" << argument.substr(9) << "'\n";
            return 2;
        } else if (argument.starts_with("-")) {
            std::cerr << "error: unknown audit option '" << argument << "'\n";
            return 2;
        } else {
            paths.push_back(argument);
        }
    }

    if (paths.empty()) {
        std::cerr << "error: audit needs at least one binary\n";
        return 2;
    }

    std::vector<mosaic::audit::BinaryInfo> binaries;
    binaries.reserve(paths.size());
    for (const std::string& path : paths) {
        std::string error;
        auto info = mosaic::audit::inspect_file(path, error);
        if (!info) {
            std::cerr << "error: " << error << '\n';
            return 1;
        }
        binaries.push_back(std::move(*info));
    }

    output << (json ? mosaic::audit::render_json(binaries) : mosaic::audit::render_human(binaries));
    if (json) {
        output << '\n';
    }
    return 0;
}

}
