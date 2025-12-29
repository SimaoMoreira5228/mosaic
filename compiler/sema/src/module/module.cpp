#include "module/module.hpp"

#include <string>
#include <string_view>

#include "package/package.hpp"

namespace mosaic::sema {

namespace {

std::string_view file_stem(std::string_view path) {
    const std::size_t slash = path.find_last_of('/');
    if (slash != std::string_view::npos) {
        path.remove_prefix(slash + 1);
    }

    const std::size_t dot = path.find_last_of('.');
    if (dot != std::string_view::npos && dot > 0) {
        path.remove_suffix(path.size() - dot);
    }

    return path;
}

}

base::Symbol join_path(std::span<const base::Symbol> segments, base::Interner& interner) {
    std::string joined;

    for (const base::Symbol segment : segments) {
        if (!joined.empty()) {
            joined += '.';
        }
        joined += interner.resolve(segment);
    }

    return interner.intern(joined);
}

std::vector<ModuleId> assign_modules(
    std::span<const Unit> units,
    const base::SourceMap& sources,
    base::Interner& interner,
    ModuleTable& modules
) {
    std::vector<ModuleId> assigned;
    assigned.reserve(units.size());

    for (const Unit& unit : units) {
        const front::Ast& ast = *unit.ast;

        if (ast.module.has_declaration) {
            const auto path = ast.symbol_lists[ast.module.path];
            assigned.push_back(modules.intern(join_path(path, interner), path.back()));
            continue;
        }

        const base::Symbol stem = interner.intern(file_stem(sources.file(unit.file).path()));
        assigned.push_back(modules.intern(stem, stem));
    }

    return assigned;
}

}
