#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

#include "ast/dump.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "lexer/lexer.hpp"
#include "parser/parser.hpp"
#include "source_map.hpp"

namespace {

constexpr int exit_ok = 0;
constexpr int exit_failure = 1;
constexpr int exit_usage = 2;

int usage() {
    std::cerr << "usage: mosaic <lex|parse> <file.mos>\n";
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

std::optional<mosaic::base::FileId>
load_source(const std::string& path, mosaic::base::SourceMap& sources) {
    std::string contents;
    if (!read_file(path, contents)) {
        std::cerr << "error: cannot read " << path << '\n';
        return std::nullopt;
    }

    const auto added = sources.add(path, std::move(contents));
    if (!added) {
        std::cerr << "error: " << path << " is too large or is not valid UTF-8\n";
        return std::nullopt;
    }

    return *added;
}

int lex_command(const std::string& path) {
    mosaic::base::SourceMap sources;
    const auto added = load_source(path, sources);
    if (!added) {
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

int parse_command(const std::string& path) {
    mosaic::base::SourceMap sources;
    const auto added = load_source(path, sources);
    if (!added) {
        return exit_failure;
    }

    const mosaic::base::SourceFile& file = sources.file(*added);
    mosaic::base::Diagnostics diagnostics;
    mosaic::base::Interner interner;
    const mosaic::front::Ast ast = mosaic::front::parse(*added, file.text(), interner, diagnostics);

    for (const auto& diagnostic : diagnostics.all()) {
        std::cerr << mosaic::base::render(diagnostic, sources);
    }

    if (diagnostics.has_errors()) {
        return exit_failure;
    }

    std::cout << mosaic::front::dump(ast, interner);
    return exit_ok;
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
    if (command == "parse") {
        return parse_command(argv[2]);
    }
    return usage();
}
