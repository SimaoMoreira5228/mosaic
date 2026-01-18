#include <algorithm>
#include <cstddef>
#include <variant>

#include "package/package.hpp"

namespace mosaic::sema {

namespace {

bool has_closed_members(const Package& package, DefId owner) {
    const Def& def = package.defs[owner];

    if (def.kind == DefKind::Enum) {
        return true;
    }

    if (def.kind != DefKind::Struct) {
        return false;
    }

    const front::Item& item = package.ast(def.unit).items[def.item];
    return std::get<front::StructItem>(item.data).conforms.empty();
}

bool is_visible(const Def& def, ModuleId from) {
    return def.is_pub || def.module == from;
}

MemberLookup find_module_member(
    const Package& package,
    const Resolution& base,
    base::Symbol name,
    ModuleId from,
    std::size_t depth
) {
    constexpr std::size_t max_reexport_depth = 16;
    if (depth >= max_reexport_depth) {
        return MemberLookup{};
    }

    const ModuleInfo& module = package.modules[ModuleId{base.id}];
    const auto found = module.items.find(name);
    if (found != module.items.end()) {
        const Resolution resolution{.kind = ResKind::Item, .id = found->second.value};
        const bool visible = is_visible(package.defs[found->second], from);
        return MemberLookup{
            .status = visible ? MemberStatus::Found : MemberStatus::Private,
            .resolution = resolution,
        };
    }

    for (const ModuleId re_export : module.re_exports) {
        const Resolution nested_base{.kind = ResKind::Module, .id = re_export.value};
        const MemberLookup nested = find_module_member(package, nested_base, name, from, depth + 1);
        if (nested.status == MemberStatus::Found) {
            return nested;
        }
    }

    return MemberLookup{.status = MemberStatus::Missing, .resolution = {}};
}

MemberLookup
find_type_member(const Package& package, const Resolution& base, base::Symbol name, ModuleId from) {
    const DefId owner{base.id};
    if (!owner.valid()) {
        return MemberLookup{};
    }

    const DefId member = package.members.find(owner, name);
    if (!member.valid()) {
        const bool closed = has_closed_members(package, owner);
        return MemberLookup{
            .status = closed ? MemberStatus::Missing : MemberStatus::Opaque,
            .resolution = {},
        };
    }

    const Def& def = package.defs[member];
    const Resolution resolution{.kind = ResKind::Item, .id = member.value};
    const bool visible = def.kind == DefKind::Variant || is_visible(def, from);
    return MemberLookup{
        .status = visible ? MemberStatus::Found : MemberStatus::Private,
        .resolution = resolution,
    };
}

}

Resolution Package::find_global(std::uint32_t unit, base::Symbol name) const {
    const auto& items = modules[unit_modules[unit]].items;

    const auto item = items.find(name);
    if (item != items.end()) {
        return Resolution{.kind = ResKind::Item, .id = item->second.value};
    }

    const ImportTable& imports = unit_imports[unit];
    const auto import = imports.find(name);
    if (import != imports.end()) {
        const ResKind kind = import->second.is_c ? ResKind::CNamespace : ResKind::Module;
        return Resolution{.kind = kind, .id = import->second.id};
    }

    const DefId builtin = builtins.find(name);
    if (builtin.valid()) {
        return Resolution{.kind = ResKind::Builtin, .id = builtin.value};
    }

    return Resolution{};
}

MemberLookup Package::find_member(const Resolution& base, base::Symbol name, ModuleId from) const {
    switch (base.kind) {
    case ResKind::Module:
        return find_module_member(*this, base, name, from, 0);
    case ResKind::CNamespace:
        return MemberLookup{
            .status = MemberStatus::Found,
            .resolution = Resolution{.kind = ResKind::CMember, .id = base.id, .aux = name.value},
        };
    case ResKind::Item:
    case ResKind::Builtin:
    case ResKind::SelfType:
        return find_type_member(*this, base, name, from);
    default:
        return MemberLookup{};
    }
}

DefId Package::find_type_def(std::uint32_t unit, front::TypeId type) const {
    const auto* path = std::get_if<front::PathType>(&ast(unit).types[type].data);
    if (path == nullptr) {
        return DefId{};
    }

    const auto segments = ast(unit).symbol_lists[path->segments];
    Resolution current = find_global(unit, segments[0]);

    for (std::size_t i = 1; i < segments.size() && current.resolved(); ++i) {
        const MemberLookup member = find_member(current, segments[i], unit_modules[unit]);
        current = member.resolution;
    }

    const bool is_def = current.kind == ResKind::Item || current.kind == ResKind::Builtin;
    return is_def ? DefId{current.id} : DefId{};
}

void Package::member_names(const Resolution& base, std::vector<base::Symbol>& out) const {
    if (base.kind == ResKind::Module) {
        std::vector<ModuleId> pending{ModuleId{base.id}};
        std::vector<ModuleId> visited;

        while (!pending.empty()) {
            const ModuleId id = pending.back();
            pending.pop_back();

            if (std::ranges::find(visited, id) != visited.end()) {
                continue;
            }
            visited.push_back(id);

            const ModuleInfo& module = modules[id];
            for (const auto& [name, def] : module.items) {
                if (defs[def].is_pub && std::ranges::find(out, name) == out.end()) {
                    out.push_back(name);
                }
            }

            pending.insert(pending.end(), module.re_exports.begin(), module.re_exports.end());
        }
        return;
    }

    if (DefId{base.id}.valid()) {
        members.names_of(DefId{base.id}, out);
    }
}

base::Symbol Package::name_of(const Resolution& resolution) const {
    switch (resolution.kind) {
    case ResKind::Module:
        return modules[ModuleId{resolution.id}].path;
    case ResKind::Item:
    case ResKind::Builtin:
    case ResKind::CNamespace:
        return defs[DefId{resolution.id}].name;
    case ResKind::SelfType:
        return DefId{resolution.id}.valid() ? defs[DefId{resolution.id}].name : names.self_type;
    default:
        return base::Symbol{};
    }
}

bool is_path_like(const Package& package, const Resolution& resolution) {
    switch (resolution.kind) {
    case ResKind::Module:
    case ResKind::CNamespace:
    case ResKind::SelfType:
    case ResKind::GenericParam:
        return true;
    case ResKind::Item: {
        const DefKind kind = package.defs[DefId{resolution.id}].kind;
        return kind == DefKind::Struct || kind == DefKind::Enum || kind == DefKind::Interface ||
            kind == DefKind::TypeAlias;
    }
    case ResKind::Builtin: {
        const BuiltinKind kind = builtin_kind(package.defs[DefId{resolution.id}]);
        return kind != BuiltinKind::Variant && kind != BuiltinKind::Function;
    }
    default:
        return false;
    }
}

}
