#include <format>
#include <variant>

#include "report/report.hpp"
#include "resolve/item/resolver.hpp"

namespace mosaic::sema {

Resolution Resolver::find_field(base::Symbol name) const {
    if (!self_.fields_owner.valid()) {
        return Resolution{};
    }

    const Def& def = package_.defs[self_.fields_owner];
    const front::Ast& tree = package_.ast(def.unit);
    const auto& decl = std::get<front::StructItem>(tree.items[def.item].data);

    const auto fields = tree.fields[decl.fields];
    for (std::uint32_t i = 0; i < fields.size(); ++i) {
        if (fields[i].name == name) {
            return Resolution{
                .kind = ResKind::Field,
                .id = decl.fields.start + i,
                .aux = self_.fields_owner.value,
            };
        }
    }

    return Resolution{};
}

Resolution Resolver::resolve_name(base::Symbol name, base::Span span, NameMode mode) {
    if (mode == NameMode::Value) {
        const std::uint32_t local = scope_.lookup(name);
        if (local != Resolution::none) {
            return Resolution{.kind = ResKind::Local, .id = local};
        }
    }

    for (std::size_t i = generics_.size(); i > 0; --i) {
        if (generics_[i - 1].name == name) {
            return Resolution{.kind = ResKind::GenericParam, .id = generics_[i - 1].index};
        }
    }

    if (mode == NameMode::Value) {
        const Resolution field = find_field(name);
        if (field.resolved()) {
            return field;
        }
    }

    if (name == package_.names.self_type && self_.active) {
        return Resolution{.kind = ResKind::SelfType, .id = self_.type.value};
    }

    const Resolution global = package_.find_global(unit_, name);
    if (global.resolved()) {
        return global;
    }

    report_unresolved_name(name, span, mode);
    return Resolution{};
}

Resolution
Resolver::resolve_segments(base::Span span, std::span<const base::Symbol> segments, NameMode mode) {
    if (segments.empty()) {
        return Resolution{};
    }

    Resolution current = resolve_name(segments[0], span, mode);

    for (std::size_t i = 1; i < segments.size(); ++i) {
        if (!current.resolved()) {
            return current;
        }
        current = resolve_member(current, segments[i], span);
    }

    return current;
}

Resolution Resolver::resolve_member(const Resolution& base, base::Symbol name, base::Span span) {
    if (!is_path_like(package_, base)) {
        return Resolution{};
    }

    if (base.kind == ResKind::Module) {
        const ModuleId module{base.id};
        if (module.value < package_.modules.size() &&
            text(package_.modules[module].path) == "std.fmt") {
            const std::string_view member = text(name);
            if (member == "format" || member == "write_fmt") {
                const DefId builtin = package_.builtins.find(name);
                if (builtin.valid()) {
                    return Resolution{.kind = ResKind::Builtin, .id = builtin.value};
                }
            }
        }
    }

    const MemberLookup found = package_.find_member(base, name, module_);

    switch (found.status) {
    case MemberStatus::Found:
        return found.resolution;
    case MemberStatus::Private:
        report_private(found.resolution, span);
        return found.resolution;
    case MemberStatus::Missing:
        report_unresolved_member(base, name, span);
        return Resolution{};
    case MemberStatus::Opaque:
        break;
    }

    return Resolution{};
}

void Resolver::report_unresolved_name(base::Symbol name, base::Span span, NameMode mode) {
    candidates_.clear();

    if (mode == NameMode::Value) {
        scope_.names(candidates_);
    }
    for (const GenericEntry& generic : generics_) {
        candidates_.push_back(generic.name);
    }
    if (mode == NameMode::Value && self_.fields_owner.valid()) {
        const Def& def = package_.defs[self_.fields_owner];
        const front::Ast& tree = package_.ast(def.unit);
        const auto& decl = std::get<front::StructItem>(tree.items[def.item].data);
        for (const front::Field& field : tree.fields[decl.fields]) {
            candidates_.push_back(field.name);
        }
    }
    for (const auto& [item, def] : package_.modules[module_].items) {
        candidates_.push_back(item);
    }
    for (const auto& [alias, binding] : package_.unit_imports[unit_]) {
        candidates_.push_back(alias);
    }
    for (const auto& [builtin, def] : package_.builtins.all()) {
        candidates_.push_back(builtin);
    }

    const auto closest = closest_name(text(name), candidates_, interner_);
    const std::string_view what = mode == NameMode::Type ? "type " : "";

    error(
        resolve_error::unresolved,
        span,
        with_suggestion(
            std::format("cannot find {}`{}` in this scope", what, text(name)),
            closest,
            interner_
        )
    );
}

void Resolver::report_unresolved_member(
    const Resolution& base,
    base::Symbol name,
    base::Span span
) {
    candidates_.clear();
    package_.member_names(base, candidates_);

    const auto closest = closest_name(text(name), candidates_, interner_);
    error(
        resolve_error::unresolved,
        span,
        with_suggestion(
            std::format("cannot find `{}` in `{}`", text(name), text(package_.name_of(base))),
            closest,
            interner_
        )
    );
}

void Resolver::report_private(const Resolution& resolution, base::Span span) {
    const Def& def = package_.defs[DefId{resolution.id}];

    error(
        resolve_error::private_item,
        span,
        std::format(
            "`{}` is private to module `{}`",
            text(def.name),
            text(package_.modules[def.module].path)
        )
    );
}

}
