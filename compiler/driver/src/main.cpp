#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>

#include "diagnostics.hpp"
#include "lexer/lexer.hpp"
#include "source_map.hpp"

namespace {

constexpr int exit_ok = 0;
constexpr int exit_failure = 1;
constexpr int exit_usage = 2;

int usage() {
    std::cerr << "usage: mosaic lex <file.mos>\n";
    return exit_usage;
}

bool read_file(const std::string& path, std::string& contents) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return false;
    }
    contents.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    return !stream.bad();
}

int lex_command(const std::string& path) {
    std::string contents;
    if (!read_file(path, contents)) {
        std::cerr << "error: cannot read " << path << '\n';
        return exit_failure;
    }

    mosaic::base::SourceMap sources;
    const auto added = sources.add(path, std::move(contents));
    if (!added) {
        std::cerr << "error: " << path << " is too large or is not valid UTF-8\n";
        return exit_failure;
    }

    const mosaic::base::SourceFile& file = sources.file(*added);
    mosaic::base::Diagnostics diagnostics;
    const auto tokens = mosaic::front::tokenize(*added, file.text(), diagnostics);

    for (const auto& token : tokens) {
        const auto where = file.line_column(token.start);
        std::cout << where.line << ':' << where.byte_column << '\t'
                  << mosaic::front::token_kind_name(token.kind) << '\t' << file.slice(token.span())
                  << '\n';
    }

    for (const auto& diagnostic : diagnostics.all()) {
        std::cerr << mosaic::base::render(diagnostic, sources);
    }
    return diagnostics.has_errors() ? exit_failure : exit_ok;
}

}

int main(int argc, char** argv) {
    if (argc != 3) {
        return usage();
    }

    const std::string_view command = argv[1];
    if (command == "lex") {
        return lex_command(argv[2]);
    }
    return usage();
}
