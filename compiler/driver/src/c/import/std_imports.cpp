#include "c/import/std_imports.hpp"

#include <string>
#include <string_view>

#include "parser/parser.hpp"
#include "stdlib.hpp"

namespace mosaic::driver {

namespace {

bool is_loaded(const SourceSet& set, const base::SourceMap& sources, std::string_view path) {
    for (const base::FileId file : set.files) {
        if (sources.file(file).path() == path) {
            return true;
        }
    }
    return false;
}

std::string join_path(
    const front::Ast& ast,
    const base::Interner& interner,
    front::List<base::Symbol> segments
) {
    std::string joined;

    for (const base::Symbol segment : ast.symbol_lists[segments]) {
        if (!joined.empty()) {
            joined += '.';
        }
        joined += interner.resolve(segment);
    }
    return joined;
}

}

void load_std_imports(
    SourceSet& set,
    base::SourceMap& sources,
    base::Interner& interner,
    base::Diagnostics& diagnostics
) {
    for (std::size_t unit = 0; unit < set.asts.size(); ++unit) {
        const std::size_t import_count = set.asts[unit].module.imports.count;

        for (std::size_t i = 0; i < import_count; ++i) {
            const front::Ast& ast = set.asts[unit];
            const front::Import& import = ast.imports[ast.module.imports][i];
            if (import.is_c) {
                continue;
            }

            const std::string path = join_path(ast, interner, import.path);
            const stdlib::Module* module = stdlib::find(path);
            if (module == nullptr || is_loaded(set, sources, module->path)) {
                continue;
            }

            const auto added = sources.add(std::string(module->path), std::string(module->text));
            if (!added) {
                continue;
            }

            set.files.push_back(*added);
            set.asts.push_back(
                front::parse(*added, sources.file(*added).text(), interner, diagnostics)
            );
        }
    }
}

}
