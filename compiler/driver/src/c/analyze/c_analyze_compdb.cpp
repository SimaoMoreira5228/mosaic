#include "c/analyze/c_analyze_compdb.hpp"

#include <cctype>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "lsp/protocol/json.hpp"

namespace mosaic::driver {

namespace {

enum class Quote : std::uint8_t {
    None,
    Single,
    Double,
};

std::expected<std::vector<std::string>, std::string> shell_split(std::string_view text) {
    std::vector<std::string> tokens;
    std::string current;
    bool in_token = false;
    Quote quote = Quote::None;

    for (std::size_t index = 0; index < text.size(); ++index) {
        const char character = text[index];
        if (quote == Quote::Single) {
            if (character == '\'') {
                quote = Quote::None;
            } else {
                current.push_back(character);
            }
            continue;
        }
        if (quote == Quote::Double) {
            if (character == '"') {
                quote = Quote::None;
            } else if (character == '\\' && index + 1 < text.size()) {
                current.push_back(text[++index]);
            } else {
                current.push_back(character);
            }
            continue;
        }

        const auto byte = static_cast<unsigned char>(character);
        if (std::isspace(byte) != 0) {
            if (in_token) {
                tokens.push_back(std::move(current));
                current.clear();
                in_token = false;
            }
            continue;
        }
        if (character == '\'') {
            quote = Quote::Single;
            in_token = true;
            continue;
        }
        if (character == '"') {
            quote = Quote::Double;
            in_token = true;
            continue;
        }
        if (character == '\\' && index + 1 < text.size()) {
            current.push_back(text[++index]);
            in_token = true;
            continue;
        }
        current.push_back(character);
        in_token = true;
    }

    if (quote != Quote::None) {
        return std::unexpected("unterminated quote in compilation command");
    }
    if (in_token) {
        tokens.push_back(std::move(current));
    }
    return tokens;
}

void take_next(const std::vector<std::string>& tokens, std::size_t& index, std::string& target) {
    if (index + 1 < tokens.size()) {
        target = tokens[++index];
    }
}

void skip_next(const std::vector<std::string>& tokens, std::size_t& index) {
    if (index + 1 < tokens.size()) {
        ++index;
    }
}

void apply_argument(
    std::string_view argument,
    const std::vector<std::string>& tokens,
    std::size_t& index,
    c_analyze::Options& options
) {
    if (argument == "-c") {
        return;
    }
    if (argument == "-o") {
        skip_next(tokens, index);
        return;
    }
    if (argument == "-I") {
        std::string value;
        take_next(tokens, index, value);
        if (!value.empty()) {
            options.include_dirs.push_back(std::move(value));
        }
        return;
    }
    if (argument.size() > 2 && argument.starts_with("-I")) {
        options.include_dirs.emplace_back(argument.substr(2));
        return;
    }
    if (argument == "-D") {
        std::string value;
        take_next(tokens, index, value);
        if (!value.empty()) {
            options.defines.push_back(std::move(value));
        }
        return;
    }
    if (argument.size() > 2 && argument.starts_with("-D")) {
        options.defines.emplace_back(argument.substr(2));
        return;
    }
    if (argument == "-U") {
        std::string value;
        take_next(tokens, index, value);
        if (!value.empty()) {
            options.undefines.push_back(std::move(value));
        }
        return;
    }
    if (argument.size() > 2 && argument.starts_with("-U")) {
        options.undefines.emplace_back(argument.substr(2));
        return;
    }
    if (argument.starts_with("-std=")) {
        options.standard = std::string(argument.substr(5));
        return;
    }
    if (argument == "-std") {
        take_next(tokens, index, options.standard);
        return;
    }
    if (argument.starts_with("--target=")) {
        options.target = std::string(argument.substr(9));
        return;
    }
    if (argument == "--target") {
        take_next(tokens, index, options.target);
        return;
    }
    if (argument == "-target") {
        take_next(tokens, index, options.target);
        return;
    }
    if (argument.starts_with("--sysroot=")) {
        options.sysroot = std::string(argument.substr(10));
        return;
    }
    if (argument == "--sysroot") {
        take_next(tokens, index, options.sysroot);
    }
}

void resolve_paths(std::string_view directory, c_analyze::Options& options) {
    const std::filesystem::path base(directory);
    for (std::string& include_dir : options.include_dirs) {
        std::filesystem::path path(include_dir);
        if (path.is_relative() && !base.empty()) {
            include_dir = (base / path).lexically_normal().string();
        }
    }
    if (!options.sysroot.empty()) {
        std::filesystem::path path(options.sysroot);
        if (path.is_relative() && !base.empty()) {
            options.sysroot = (base / path).lexically_normal().string();
        }
    }
}

void append_key(std::string& key, std::string_view value) {
    key.append(value);
    key.push_back('\0');
}

std::string dedup_key(const std::string& path, const c_analyze::Options& options) {
    std::string key;
    append_key(key, path);
    append_key(key, options.standard);
    append_key(key, options.target);
    append_key(key, options.sysroot);
    for (const std::string& include_dir : options.include_dirs) {
        append_key(key, include_dir);
    }
    key += '\n';
    for (const std::string& define : options.defines) {
        append_key(key, define);
    }
    key += '\n';
    for (const std::string& undefine : options.undefines) {
        append_key(key, undefine);
    }
    return key;
}

}

std::expected<std::vector<AnalysisInput>, std::string>
load_compilation_database(std::string_view path) {
    std::ifstream stream(std::string(path), std::ios::binary);
    if (!stream) {
        return std::unexpected("cannot read compilation database '" + std::string(path) + "'");
    }
    const std::string text(
        (std::istreambuf_iterator<char>(stream)),
        std::istreambuf_iterator<char>()
    );

    const std::expected<lsp::Json, std::string> parsed = lsp::parse_json(text);
    if (!parsed) {
        return std::unexpected(
            "invalid compilation database '" + std::string(path) + "': " + parsed.error()
        );
    }
    if (!parsed->is_array()) {
        return std::unexpected(
            "compilation database '" + std::string(path) + "' must be a JSON array"
        );
    }

    std::vector<AnalysisInput> inputs;
    inputs.reserve(parsed->elements().size());
    std::set<std::string> seen;

    for (std::size_t index = 0; index < parsed->elements().size(); ++index) {
        const lsp::Json& entry = parsed->elements()[index];
        const std::string where = "compilation database entry " + std::to_string(index + 1);
        if (!entry.is_object()) {
            return std::unexpected(where + " is not an object");
        }

        const lsp::Json* directory = entry.find("directory");
        if (directory == nullptr || !directory->is_string()) {
            return std::unexpected(where + " has no string 'directory'");
        }
        const lsp::Json* file = entry.find("file");
        if (file == nullptr || !file->is_string()) {
            return std::unexpected(where + " has no string 'file'");
        }

        std::vector<std::string> tokens;
        if (const lsp::Json* arguments = entry.find("arguments")) {
            if (!arguments->is_array()) {
                return std::unexpected(where + " has a non-array 'arguments'");
            }
            tokens.reserve(arguments->elements().size());
            for (const lsp::Json& element : arguments->elements()) {
                if (!element.is_string()) {
                    return std::unexpected(where + " has a non-string 'arguments' element");
                }
                tokens.push_back(element.as_string());
            }
        } else if (const lsp::Json* command = entry.find("command")) {
            if (!command->is_string()) {
                return std::unexpected(where + " has a non-string 'command'");
            }
            std::expected<std::vector<std::string>, std::string> split =
                shell_split(command->as_string());
            if (!split) {
                return std::unexpected(where + ": " + split.error());
            }
            tokens = std::move(*split);
        } else {
            return std::unexpected(where + " needs 'arguments' or 'command'");
        }
        if (tokens.empty()) {
            return std::unexpected(where + " has an empty command line");
        }

        c_analyze::Options options;
        for (std::size_t token = 0; token < tokens.size(); ++token) {
            apply_argument(tokens[token], tokens, token, options);
        }
        resolve_paths(directory->as_string(), options);

        std::filesystem::path resolved(file->as_string());
        if (resolved.is_relative()) {
            resolved = std::filesystem::path(directory->as_string()) / resolved;
        }
        resolved = resolved.lexically_normal();
        const std::string resolved_path = resolved.string();

        std::string key = dedup_key(resolved_path, options);
        if (!seen.insert(std::move(key)).second) {
            continue;
        }
        inputs.push_back(AnalysisInput{.path = resolved_path, .options = std::move(options)});
    }

    return inputs;
}

}
