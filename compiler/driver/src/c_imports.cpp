#include "c_imports.hpp"

#include <filesystem>
#include <format>
#include <set>
#include <string>
#include <vector>

#include "importer.hpp"
#include "parser/parser.hpp"

namespace mosaic::driver {

namespace {

struct Request {
    base::FileId file;
    base::Span span;
    std::string header;
    std::string module;
};

}

void load_c_imports(
    SourceSet& set,
    base::SourceMap& sources,
    base::Interner& interner,
    base::Diagnostics& diagnostics
) {
    std::vector<Request> requests;
    std::set<std::string> headers;
    std::vector<std::string>& include_dirs = set.include_dirs;
    std::set<std::string> seen_dirs(include_dirs.begin(), include_dirs.end());

    for (std::size_t unit = 0; unit < set.asts.size(); ++unit) {
        const std::filesystem::path source = sources.file(set.files[unit]).path();
        const std::string directory = source.parent_path().string();
        if (!directory.empty() && seen_dirs.insert(directory).second) {
            include_dirs.push_back(directory);
        }

        std::error_code error;
        std::filesystem::path current = source.parent_path();
        while (!current.empty()) {
            if (std::filesystem::is_regular_file(current / "mosaic.toml", error)) {
                const std::string root = current.string();
                if (seen_dirs.insert(root).second) {
                    include_dirs.push_back(root);
                }
                break;
            }

            const std::filesystem::path parent = current.parent_path();
            if (parent == current) {
                break;
            }
            current = parent;
        }
    }
    if (seen_dirs.insert(".").second) {
        include_dirs.emplace_back(".");
    }

    for (std::size_t unit = 0; unit < set.asts.size(); ++unit) {
        const front::Ast& ast = set.asts[unit];

        for (const front::Import& import : ast.imports[ast.module.imports]) {
            if (!import.is_c || !import.header) {
                continue;
            }

            const std::string header = std::string(interner.resolve(*import.header));
            if (!headers.insert(header).second) {
                continue;
            }

            requests.push_back(
                Request{
                    .file = set.files[unit],
                    .span = import.span,
                    .header = header,
                    .module = std::format("c.h{}", import.header->value),
                }
            );
        }
    }

    for (const Request& request : requests) {
        std::string error;
        const std::optional<std::string> text = c_import::generate(
            request.header,
            request.module,
            include_dirs,
            set.defines,
            set.standard,
            error
        );
        if (!text) {
            diagnostics.error("E-C-IMPORT", request.file, request.span, error);
            continue;
        }

        const std::string path = std::format("c-import/{}", request.header);
        const auto added = sources.add(path, *text);
        if (!added) {
            diagnostics.error(
                "E-C-IMPORT",
                request.file,
                request.span,
                std::format("cannot add the generated module for {}", request.header)
            );
            continue;
        }

        set.files.push_back(*added);
        set.asts.push_back(
            front::parse(*added, sources.file(*added).text(), interner, diagnostics)
        );
        set.includes.push_back(request.header);
    }
}

}
