#include "module/imports.hpp"

#include <algorithm>
#include <format>
#include <string>
#include <vector>

#include "package/package.hpp"
#include "report/report.hpp"

namespace mosaic::sema {

namespace {

class ImportCollector {
  public:
    ImportCollector(Package& package, base::Interner& interner, base::Diagnostics& diagnostics) :
        package_(package), interner_(interner), diagnostics_(diagnostics) {
    }

    void collect_unit(std::uint32_t unit, std::vector<ModuleEdge>& edges) {
        unit_ = unit;
        const front::Ast& ast = package_.ast(unit);

        for (const front::Import& import : ast.imports[ast.module.imports]) {
            if (import.is_c) {
                collect_c_import(import);
            } else {
                collect_module_import(import, edges);
            }
        }
    }

  private:
    [[nodiscard]] Site site(base::Span span) const {
        return Site{.file = package_.units[unit_].file, .span = span};
    }

    void collect_c_import(const front::Import& import) {
        if (!import.alias) {
            diagnostics_.error(
                resolve_error::c_alias,
                package_.units[unit_].file,
                import.span,
                "a C import needs a namespace name: `import c \"...\" as name;`"
            );
            return;
        }

        if (!import.header) {
            diagnostics_.error(
                resolve_error::c_alias,
                package_.units[unit_].file,
                import.span,
                "a C import needs a header path"
            );
            return;
        }

        const base::Symbol module_path = import.module
            ? *import.module
            : interner_.intern(std::format("c.h{}", import.header->value));
        const ModuleId imported = package_.modules.find(module_path);
        if (imported.valid()) {
            bind(
                *import.alias,
                ImportBinding{.is_c = false, .id = imported.value, .span = import.span}
            );
            return;
        }

        const DefId def = package_.defs.add(
            Def{
                .kind = DefKind::CNamespace,
                .is_pub = false,
                .name = *import.alias,
                .module = package_.unit_modules[unit_],
                .unit = unit_,
                .index = import.header->value,
                .span = import.span,
            }
        );
        bind(*import.alias, ImportBinding{.is_c = true, .id = def.value, .span = import.span});
    }

    void collect_module_import(const front::Import& import, std::vector<ModuleEdge>& edges) {
        const auto segments = package_.ast(unit_).symbol_lists[import.path];
        const base::Symbol path = join_path(segments, interner_);

        const ModuleId target = package_.modules.find(path);
        if (!target.valid()) {
            report_unknown(path, import.span);
            return;
        }

        edges.push_back(
            ModuleEdge{
                .from = package_.unit_modules[unit_],
                .to = target,
                .unit = unit_,
                .span = import.span,
            }
        );

        if (import.is_pub) {
            ModuleInfo& owner = package_.modules[package_.unit_modules[unit_]];
            const bool known =
                std::ranges::find(owner.re_exports, target) != owner.re_exports.end();
            if (target != package_.unit_modules[unit_] && !known) {
                owner.re_exports.push_back(target);
            }
        }

        const base::Symbol name = import.alias ? *import.alias : segments.back();
        bind(name, ImportBinding{.is_c = false, .id = target.value, .span = import.span});
    }

    void report_unknown(base::Symbol path, base::Span span) {
        std::vector<base::Symbol> known;
        known.reserve(package_.modules.size());
        for (std::uint32_t i = 0; i < package_.modules.size(); ++i) {
            known.push_back(package_.modules[ModuleId{i}].path);
        }

        const auto candidate = closest_name(interner_.resolve(path), known, interner_);
        diagnostics_.error(
            resolve_error::unknown_module,
            package_.units[unit_].file,
            span,
            with_suggestion(
                std::format("unknown module `{}`", interner_.resolve(path)),
                candidate,
                interner_
            )
        );
    }

    void bind(base::Symbol name, ImportBinding binding) {
        const ModuleInfo& module = package_.modules[package_.unit_modules[unit_]];
        const auto item = module.items.find(name);
        if (item != module.items.end()) {
            const Def& first = package_.defs[item->second];
            report_duplicate(
                diagnostics_,
                std::format(
                    "import name `{}` conflicts with an item in module `{}`",
                    interner_.resolve(name),
                    interner_.resolve(module.path)
                ),
                site(binding.span),
                Site{.file = package_.units[first.unit].file, .span = first.span}
            );
            return;
        }

        ImportTable& table = package_.unit_imports[unit_];
        const auto [slot, inserted] = table.try_emplace(name, binding);
        if (inserted) {
            return;
        }

        report_duplicate(
            diagnostics_,
            std::format("import name `{}` is already used", interner_.resolve(name)),
            site(binding.span),
            site(slot->second.span)
        );
    }

    Package& package_;
    base::Interner& interner_;
    base::Diagnostics& diagnostics_;
    std::uint32_t unit_ = 0;
};

}

std::vector<ModuleEdge>
collect_imports(Package& package, base::Interner& interner, base::Diagnostics& diagnostics) {
    std::vector<ModuleEdge> edges;
    ImportCollector collector(package, interner, diagnostics);

    package.unit_imports.assign(package.units.size(), ImportTable{});
    for (std::uint32_t unit = 0; unit < package.units.size(); ++unit) {
        collector.collect_unit(unit, edges);
    }

    return edges;
}

}
