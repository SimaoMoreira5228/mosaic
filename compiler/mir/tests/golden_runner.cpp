#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "check/check.hpp"
#include "diagnostics.hpp"
#include "dump/dump.hpp"
#include "interner.hpp"
#include "lower/lower.hpp"
#include "package/resolve.hpp"
#include "parser/parser.hpp"
#include "source_map.hpp"
#include "verify/verify.hpp"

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

std::string render_golden(const mosaic::base::SourceMap& sources, mosaic::base::FileId id) {
    using namespace mosaic;

    const base::SourceFile& file = sources.file(id);
    base::Diagnostics diagnostics;
    base::Interner interner;
    const front::Ast ast = front::parse(id, file.text(), interner, diagnostics);

    std::string out;
    if (!diagnostics.has_errors()) {
        const std::vector<sema::Unit> units = {sema::Unit{.file = id, .ast = &ast}};
        const sema::Resolved resolved =
            sema::resolve_package(units, sources, interner, diagnostics);

        if (!diagnostics.has_errors()) {
            const sema::Typed typed = sema::check_package(resolved, interner, diagnostics);

            if (!diagnostics.has_errors()) {
                const mir::Mir lowered =
                    mir::lower_package(resolved, typed, interner, diagnostics, sources);
                const mir::Env env{
                    .package = resolved.package,
                    .typed = typed,
                    .interner = interner,
                };

                if (!diagnostics.has_errors()) {
                    out += mir::dump(lowered, env);
                    for (const mir::Body& body : lowered.bodies) {
                        for (const mir::VerifyError& error : mir::verify(body, env)) {
                            out += "verify: " + mir::render(error, body, env) + '\n';
                        }
                    }
                }
            }
        }
    }

    std::string errors;
    for (const base::Diagnostic& diagnostic : diagnostics.all()) {
        if (diagnostic.severity != base::Severity::Error) {
            continue;
        }

        const base::LineColumn at = file.line_column(diagnostic.span.start);
        errors += "error[" + std::string(diagnostic.code) + "] " + std::to_string(at.line) + ':' +
            std::to_string(at.byte_column) + '\n';
    }
    return errors + out;
}

}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: mosaic_mir_golden <file.mos>\n";
        return exit_usage;
    }

    const std::filesystem::path source_path = argv[1];
    std::filesystem::path golden_path = source_path;
    golden_path.replace_extension(".mir");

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

    const std::string actual = render_golden(sources, *added);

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
