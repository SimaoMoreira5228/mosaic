#include "project/package/manifest.hpp"

#include <cctype>
#include <cstdint>
#include <format>
#include <fstream>
#include <string_view>
#include <utility>

namespace mosaic::driver {

namespace {

std::string trim(std::string_view text) {
    std::size_t first = 0;
    while (first < text.size() && std::isspace(static_cast<unsigned char>(text[first]))) {
        ++first;
    }

    std::size_t last = text.size();
    while (last > first && std::isspace(static_cast<unsigned char>(text[last - 1]))) {
        --last;
    }

    return std::string(text.substr(first, last - first));
}

std::string_view strip_comment(std::string_view line) {
    bool quoted = false;
    bool escaped = false;

    for (std::size_t i = 0; i < line.size(); ++i) {
        const char character = line[i];

        if (escaped) {
            escaped = false;
            continue;
        }
        if (quoted && character == '\\') {
            escaped = true;
            continue;
        }
        if (character == '"') {
            quoted = !quoted;
            continue;
        }
        if (!quoted && character == '#') {
            return line.substr(0, i);
        }
    }
    return line;
}

bool read_string(std::string_view text, std::size_t& cursor, std::string& out) {
    if (cursor >= text.size() || text[cursor] != '"') {
        return false;
    }
    ++cursor;

    while (cursor < text.size()) {
        const char character = text[cursor++];
        if (character == '"') {
            return true;
        }
        if (character != '\\') {
            out.push_back(character);
            continue;
        }
        if (cursor >= text.size()) {
            return false;
        }

        const char escaped = text[cursor++];
        switch (escaped) {
        case '"':
            out.push_back('"');
            break;
        case '\\':
            out.push_back('\\');
            break;
        case 'n':
            out.push_back('\n');
            break;
        case 'r':
            out.push_back('\r');
            break;
        case 't':
            out.push_back('\t');
            break;
        default:
            return false;
        }
    }
    return false;
}

void skip_space(std::string_view text, std::size_t& cursor) {
    while (cursor < text.size() && std::isspace(static_cast<unsigned char>(text[cursor]))) {
        ++cursor;
    }
}

bool parse_array(std::string_view text, std::string& error, std::vector<std::string>& out) {
    std::size_t cursor = 0;
    skip_space(text, cursor);

    if (cursor >= text.size() || text[cursor] != '[') {
        error = "expected an array";
        return false;
    }
    ++cursor;

    while (true) {
        skip_space(text, cursor);
        if (cursor < text.size() && text[cursor] == ']') {
            ++cursor;
            break;
        }

        std::string value;
        if (!read_string(text, cursor, value)) {
            error = "expected a string in the array";
            return false;
        }
        out.push_back(std::move(value));

        skip_space(text, cursor);
        if (cursor < text.size() && text[cursor] == ',') {
            ++cursor;
            continue;
        }
        if (cursor < text.size() && text[cursor] == ']') {
            ++cursor;
            break;
        }

        error = "expected `,` or `]` in the array";
        return false;
    }

    skip_space(text, cursor);
    if (cursor != text.size()) {
        error = "unexpected text after the array";
        return false;
    }
    return true;
}

bool parse_table(std::string_view text, std::string& error, Dependency& out) {
    std::size_t cursor = 0;
    skip_space(text, cursor);

    if (cursor >= text.size() || text[cursor] != '{') {
        error = "expected an inline table";
        return false;
    }
    ++cursor;

    while (true) {
        skip_space(text, cursor);
        if (cursor < text.size() && text[cursor] == '}') {
            ++cursor;
            break;
        }

        const std::size_t key_start = cursor;
        while (cursor < text.size() && text[cursor] != '=' && text[cursor] != '}') {
            ++cursor;
        }
        if (cursor >= text.size() || text[cursor] != '=') {
            error = "expected `key = value` in the dependency table";
            return false;
        }

        const std::string key = trim(text.substr(key_start, cursor - key_start));
        ++cursor;
        skip_space(text, cursor);

        std::string value;
        if (!read_string(text, cursor, value)) {
            error = std::format("expected a string value for `{}`", key);
            return false;
        }

        if (key == "path") {
            out.path = std::move(value);
        } else if (key == "git") {
            out.git = std::move(value);
        } else if (key == "rev") {
            out.rev = std::move(value);
        } else if (key == "tag") {
            out.tag = std::move(value);
        } else if (key == "branch") {
            out.branch = std::move(value);
        } else if (key == "dir") {
            out.dir = std::move(value);
        } else {
            error = std::format("unknown dependency key `{}`", key);
            return false;
        }

        skip_space(text, cursor);
        if (cursor < text.size() && text[cursor] == ',') {
            ++cursor;
            continue;
        }
        if (cursor < text.size() && text[cursor] == '}') {
            ++cursor;
            break;
        }

        error = "expected `,` or `}` in the dependency table";
        return false;
    }

    skip_space(text, cursor);
    if (cursor != text.size()) {
        error = "unexpected text after the dependency table";
        return false;
    }
    return true;
}

bool parse_sources(const std::string& value, std::string& error, Manifest& manifest) {
    std::vector<std::string> sources;
    if (!parse_array(value, error, sources)) {
        return false;
    }
    if (sources.empty()) {
        error = "`sources` must not be empty";
        return false;
    }

    manifest.sources = std::move(sources);
    return true;
}

bool parse_dependency(const std::string& value, std::string& error, Dependency& dependency) {
    if (!parse_table(value, error, dependency)) {
        return false;
    }

    if (dependency.path.has_value() == dependency.git.has_value()) {
        error =
            std::format("dependency `{}` needs exactly one of `path` or `git`", dependency.name);
        return false;
    }

    if (dependency.path) {
        if (dependency.rev || dependency.tag || dependency.branch || dependency.dir) {
            error = std::format("path dependency `{}` cannot use git fields", dependency.name);
            return false;
        }
        return true;
    }

    const int pins = static_cast<int>(dependency.rev.has_value()) +
        static_cast<int>(dependency.tag.has_value()) +
        static_cast<int>(dependency.branch.has_value());
    if (pins != 1) {
        error = std::format(
            "git dependency `{}` needs exactly one of `rev`, `tag` or `branch`",
            dependency.name
        );
        return false;
    }
    return true;
}

bool assign_c(std::string_view key, std::string_view value, std::string& error, CLibrary& library) {
    if (key == "headers") {
        return parse_array(std::string(value), error, library.headers);
    }
    if (key == "sources") {
        return parse_array(std::string(value), error, library.sources);
    }
    if (key == "include_dirs") {
        return parse_array(std::string(value), error, library.include_dirs);
    }
    if (key == "defines") {
        return parse_array(std::string(value), error, library.defines);
    }
    if (key == "cflags") {
        return parse_array(std::string(value), error, library.flags);
    }
    if (key == "link_flags") {
        return parse_array(std::string(value), error, library.link_flags);
    }
    constexpr std::string_view target_link_prefix = "link_flags_";
    if (key.starts_with(target_link_prefix)) {
        const std::string_view target = key.substr(target_link_prefix.size());
        if (target != "linux" && target != "windows" && target != "darwin" &&
            target != "freebsd") {
            error = std::format("unknown target in `{}`", key);
            return false;
        }
        return parse_array(
            std::string(value),
            error,
            library.target_link_flags[std::string(target)]
        );
    }
    if (key == "standard") {
        std::size_t cursor = 0;
        std::string standard;
        if (!read_string(value, cursor, standard)) {
            error = "`standard` must be a string";
            return false;
        }
        if (standard.empty()) {
            error = "`standard` must not be empty";
            return false;
        }
        for (const char character : standard) {
            const bool valid = (character >= 'a' && character <= 'z') ||
                (character >= 'A' && character <= 'Z') || (character >= '0' && character <= '9') ||
                character == '+' || character == '-';
            if (!valid) {
                error = "`standard` contains a character a C compiler will not accept";
                return false;
            }
        }
        library.standard = std::move(standard);
        return true;
    }

    error = std::format("unknown C library key `{}`", key);
    return false;
}

bool c_library_name(std::string_view name) {
    if (name.empty() || std::isdigit(static_cast<unsigned char>(name.front())) != 0) {
        return false;
    }

    for (const char character : name) {
        const bool valid = (character >= 'a' && character <= 'z') ||
            (character >= 'A' && character <= 'Z') || (character >= '0' && character <= '9') ||
            character == '_';
        if (!valid) {
            return false;
        }
    }
    return true;
}

bool assign_package(
    std::string_view key,
    std::string_view value,
    std::string& error,
    Manifest& manifest
) {
    if (key == "name") {
        std::size_t cursor = 0;
        std::string name;
        if (!read_string(value, cursor, name)) {
            error = "`package.name` must be a string";
            return false;
        }
        manifest.name = std::move(name);
        return true;
    }
    if (key == "sources") {
        return parse_sources(std::string(value), error, manifest);
    }
    if (key == "version" || key == "edition" || key == "profile") {
        std::size_t cursor = 0;
        std::string parsed;
        if (!read_string(value, cursor, parsed) || parsed.empty()) {
            error = std::format("`package.{}` must be a non-empty string", key);
            return false;
        }
        if (key == "version") {
            manifest.version = std::move(parsed);
        } else if (key == "edition") {
            manifest.edition = std::move(parsed);
        } else if (parsed == "core" || parsed == "alloc" || parsed == "std") {
            manifest.profile = std::move(parsed);
        } else {
            error = "`package.profile` must be `core`, `alloc` or `std`";
            return false;
        }
        return true;
    }

    error = std::format("unknown package key `{}`", key);
    return false;
}

}

std::optional<Manifest> load_manifest(const std::filesystem::path& path, std::string& error) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        error = std::format("cannot read {}", path.string());
        return std::nullopt;
    }

    Manifest manifest;
    manifest.root = path.parent_path();

    enum class Section : std::uint8_t {
        None,
        Package,
        Dependencies,
        Patch,
        CLibrary,
    };

    Section section = Section::None;
    std::size_t c_index = 0;
    std::string line;
    std::size_t line_number = 0;

    while (std::getline(stream, line)) {
        ++line_number;
        const std::string_view content = strip_comment(line);
        const std::string stripped = trim(content);

        if (stripped.empty()) {
            continue;
        }

        if (stripped.front() == '[') {
            if (stripped.size() < 2 || stripped.back() != ']') {
                error = std::format("line {}: malformed section header", line_number);
                return std::nullopt;
            }

            const std::string name =
                trim(std::string_view(stripped).substr(1, stripped.size() - 2));
            if (name == "package") {
                section = Section::Package;
            } else if (name == "dependencies") {
                section = Section::Dependencies;
            } else if (name == "patch") {
                section = Section::Patch;
            } else if (name == "c") {
                error = std::format(
                    "line {}: a C configuration needs a name: `[c.<name>]`",
                    line_number
                );
                return std::nullopt;
            } else if (name.starts_with("c.")) {
                const std::string library_name = name.substr(2);
                if (!c_library_name(library_name)) {
                    error = std::format(
                        "line {}: invalid C library name `{}`",
                        line_number,
                        library_name
                    );
                    return std::nullopt;
                }
                for (const CLibrary& existing : manifest.c_libraries) {
                    if (existing.name == library_name) {
                        error = std::format(
                            "line {}: duplicate C library `{}`",
                            line_number,
                            library_name
                        );
                        return std::nullopt;
                    }
                }
                manifest.c_libraries.push_back(
                    CLibrary{
                        .name = library_name,
                        .headers = {},
                        .sources = {},
                        .include_dirs = {},
                        .defines = {},
                        .flags = {},
                        .link_flags = {},
                        .target_link_flags = {},
                        .standard = "c11",
                    }
                );
                c_index = manifest.c_libraries.size() - 1;
                section = Section::CLibrary;
            } else {
                error = std::format("line {}: unknown section `{}`", line_number, name);
                return std::nullopt;
            }
            continue;
        }

        const std::size_t equals = stripped.find('=');
        if (equals == std::string::npos) {
            error = std::format("line {}: expected `key = value`", line_number);
            return std::nullopt;
        }

        const std::string key = trim(std::string_view(stripped).substr(0, equals));
        const std::string value = trim(std::string_view(stripped).substr(equals + 1));

        if (key.empty() || value.empty()) {
            error = std::format("line {}: expected `key = value`", line_number);
            return std::nullopt;
        }

        if (section == Section::Package) {
            if (!assign_package(key, value, error, manifest)) {
                error = std::format("line {}: {}", line_number, error);
                return std::nullopt;
            }
            continue;
        }

        if (section == Section::CLibrary) {
            if (!assign_c(key, value, error, manifest.c_libraries[c_index])) {
                error = std::format("line {}: {}", line_number, error);
                return std::nullopt;
            }
            continue;
        }

        if (section == Section::Dependencies || section == Section::Patch) {
            Dependency dependency;
            dependency.name = key;
            if (!parse_dependency(value, error, dependency)) {
                error = std::format("line {}: {}", line_number, error);
                return std::nullopt;
            }
            if (section == Section::Patch) {
                manifest.patches.push_back(std::move(dependency));
            } else {
                manifest.dependencies.push_back(std::move(dependency));
            }
            continue;
        }

        error = std::format("line {}: key outside a section", line_number);
        return std::nullopt;
    }

    if (manifest.name.empty()) {
        error = "missing `[package] name`";
        return std::nullopt;
    }
    if (manifest.sources.empty()) {
        error = "`sources` must not be empty";
        return std::nullopt;
    }

    return manifest;
}

}
