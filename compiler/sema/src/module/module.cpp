#include "module/module.hpp"

#include <format>
#include <string>
#include <string_view>

#include "module/errors.hpp"
#include "package/package.hpp"
#include "types/core/errors.hpp"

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

namespace {

void apply_module_attrs(
    const front::Ast& ast,
    base::FileId file,
    base::Interner& interner,
    base::Diagnostics& diagnostics,
    ModuleInfo& module
) {
    for (const front::Attr& attr : ast.attrs[ast.module.attrs]) {
        if (!front::unqualified_attr(ast, attr)) {
            diagnostics.error(
                type_error::attribute,
                file,
                attr.span,
                "module attributes must be intrinsic attributes"
            );
            continue;
        }
        const std::string_view name = interner.resolve(attr.name);
        const std::span<const front::ExprId> args = ast.expr_lists[attr.args];

        if (!ast.module.has_declaration) {
            diagnostics.error(
                module_error::attribute,
                file,
                attr.span,
                "module attributes need a `module` declaration"
            );
            continue;
        }

        if (name != "reloadable") {
            diagnostics.error(
                module_error::attribute,
                file,
                attr.span,
                std::format("unknown module attribute `@{}`; only `@reloadable` is supported", name)
            );
            continue;
        }

        if (!args.empty()) {
            diagnostics.error(
                module_error::attribute,
                file,
                attr.span,
                "`@reloadable` takes no arguments"
            );
            continue;
        }

        module.reloadable = true;
    }
}

void apply_post_attrs(
    const front::Ast& ast,
    base::FileId file,
    base::Interner& interner,
    base::Diagnostics& diagnostics,
    ModuleInfo& module
) {
    bool permissive = false;

    for (const front::Attr& attr : ast.attrs[ast.module.post_attrs]) {
        if (!front::unqualified_attr(ast, attr)) {
            diagnostics.error(
                type_error::attribute,
                file,
                attr.span,
                "unknown module attribute; only `@permissive` may follow the module declaration"
            );
            continue;
        }
        const std::string_view name = interner.resolve(attr.name);

        if (name != "permissive") {
            diagnostics.error(
                type_error::attribute,
                file,
                attr.span,
                std::format(
                    "unknown module attribute `@{}`; only `@permissive` may follow the module "
                    "declaration",
                    name
                )
            );
            continue;
        }

        if (attr.has_args) {
            diagnostics
                .error(type_error::attribute, file, attr.span, "`@permissive` takes no arguments");
            continue;
        }

        if (permissive) {
            diagnostics.error(
                type_error::attribute,
                file,
                attr.span,
                "duplicate module attribute `@permissive`"
            );
            continue;
        }

        permissive = true;
    }

    module.permissive = module.permissive || permissive;
}

}

std::vector<ModuleId> assign_modules(
    std::span<const Unit> units,
    const base::SourceMap& sources,
    base::Interner& interner,
    base::Diagnostics& diagnostics,
    ModuleTable& modules
) {
    std::vector<ModuleId> assigned;
    assigned.reserve(units.size());

    for (const Unit& unit : units) {
        const front::Ast& ast = *unit.ast;
        ModuleId id;

        if (ast.module.has_declaration) {
            const auto path = ast.symbol_lists[ast.module.path];
            id = modules.intern(join_path(path, interner), path.back());
        } else {
            const base::Symbol stem = interner.intern(file_stem(sources.file(unit.file).path()));
            id = modules.intern(stem, stem);
        }

        apply_module_attrs(ast, unit.file, interner, diagnostics, modules[id]);
        apply_post_attrs(ast, unit.file, interner, diagnostics, modules[id]);
        assigned.push_back(id);
    }

    return assigned;
}

}
