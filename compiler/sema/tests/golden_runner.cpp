#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <variant>
#include <vector>

#include "check/check.hpp"
#include "diagnostics.hpp"
#include "interner.hpp"
#include "package/resolve.hpp"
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

std::string where(const mosaic::base::SourceFile& file, mosaic::base::Span span) {
    const mosaic::base::LineColumn at = file.line_column(span.start);
    return std::to_string(at.line) + ':' + std::to_string(at.byte_column);
}

std::string render_golden(const mosaic::base::SourceMap& sources, mosaic::base::FileId id) {
    using namespace mosaic;

    const base::SourceFile& file = sources.file(id);
    base::Diagnostics diagnostics;
    base::Interner interner;
    const front::Ast ast = front::parse(id, file.text(), interner, diagnostics);

    std::string types;
    if (!diagnostics.has_errors()) {
        const std::vector<sema::Unit> units = {sema::Unit{.file = id, .ast = &ast}};
        const sema::Resolved resolved =
            sema::resolve_package(units, sources, interner, diagnostics);

        if (!diagnostics.has_errors()) {
            const sema::Typed typed = sema::check_package(resolved, interner, diagnostics);

            for (const front::ItemId item : ast.item_lists[ast.module.items]) {
                const auto* fn = std::get_if<front::FnItem>(&ast.items[item].data);
                const sema::FnSig* sig =
                    fn != nullptr ? typed.sigs.fn(resolved.package.item_def(0, item)) : nullptr;
                if (sig != nullptr) {
                    types += "fn " + std::string(interner.resolve(fn->name)) + ": " +
                        sema::type_name(typed, resolved.package, interner, sig->type) + '\n';
                }
            }

            for (std::uint32_t i = 0; i < ast.patterns.size(); ++i) {
                const front::PatternId pattern{i};
                const auto* binding =
                    std::get_if<front::BindingPattern>(&ast.patterns[pattern].data);
                if (binding != nullptr) {
                    types += where(file, ast.patterns[pattern].span) + ' ' +
                        std::string(interner.resolve(binding->name)) + ": " +
                        sema::type_name(
                                 typed,
                                 resolved.package,
                                 interner,
                                 typed.units[0].of(pattern)
                        ) +
                        '\n';
                }
            }
        }
    }

    std::string out;
    for (const base::Diagnostic& diagnostic : diagnostics.all()) {
        if (diagnostic.severity == base::Severity::Note) {
            continue;
        }

        const bool is_error = diagnostic.severity == base::Severity::Error;
        out += std::string(is_error ? "error[" : "warning[") + std::string(diagnostic.code) + "] " +
            where(file, diagnostic.span) + '\n';
    }

    return out + types;
}

}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: sema_golden_runner <file.mos>\n";
        return exit_usage;
    }

    const std::filesystem::path source_path = argv[1];
    std::filesystem::path golden_path = source_path;
    golden_path.replace_extension(".types");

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
