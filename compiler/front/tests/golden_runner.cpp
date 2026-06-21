#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#include "ast/dump/dump.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "parser/parser.hpp"
#include "source_map.hpp"

namespace {

constexpr int exit_ok = 0;
constexpr int exit_failure = 1;
constexpr int exit_usage = 2;

bool read_file(const std::filesystem::path& path, std::string& contents) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return false;
    }

    contents.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    return !stream.bad();
}

bool write_file(const std::filesystem::path& path, const std::string& contents) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        return false;
    }

    stream << contents;
    return stream.good();
}

bool update_requested() {
    const char* value = std::getenv("MOSAIC_UPDATE_GOLDEN");
    return value != nullptr && std::string(value) != "0" && !std::string(value).empty();
}

std::string render_golden(const mosaic::base::SourceFile& file, mosaic::base::FileId id) {
    mosaic::base::Diagnostics diagnostics;
    mosaic::base::Interner interner;
    const mosaic::front::Ast ast = mosaic::front::parse(id, file.text(), interner, diagnostics);

    std::string out;
    for (const mosaic::base::Diagnostic& diagnostic : diagnostics.all()) {
        const mosaic::base::LineColumn where = file.line_column(diagnostic.span.start);
        out += "error[" + std::string(diagnostic.code) + "] " + std::to_string(where.line) + ':' +
            std::to_string(where.byte_column) + '\n';
    }

    out += mosaic::front::dump(ast, interner);
    return out;
}

}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: golden_runner <file.mos>\n";
        return exit_usage;
    }

    const std::filesystem::path source_path = argv[1];
    std::filesystem::path golden_path = source_path;
    golden_path.replace_extension(".dump");

    std::string text;
    if (!read_file(source_path, text)) {
        std::cerr << "cannot read " << source_path << '\n';
        return exit_failure;
    }

    mosaic::base::SourceMap sources;
    const auto added = sources.add(source_path.string(), std::move(text));
    if (!added) {
        std::cerr << source_path << " is too large or is not valid UTF-8\n";
        return exit_failure;
    }

    const std::string actual = render_golden(sources.file(*added), *added);

    if (update_requested()) {
        if (!write_file(golden_path, actual)) {
            std::cerr << "cannot write " << golden_path << '\n';
            return exit_failure;
        }
        return exit_ok;
    }

    std::string expected;
    if (!read_file(golden_path, expected)) {
        std::cerr << "missing " << golden_path << "; run with MOSAIC_UPDATE_GOLDEN=1\n";
        return exit_failure;
    }

    if (expected == actual) {
        return exit_ok;
    }

    std::cerr << "golden mismatch for " << source_path << "\n--- expected\n"
              << expected << "--- actual\n"
              << actual << "--- rerun with MOSAIC_UPDATE_GOLDEN=1 to accept\n";
    return exit_failure;
}
