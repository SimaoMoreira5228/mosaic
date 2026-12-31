#include "symbols/collect.hpp"

#include <cstdint>
#include <format>
#include <string>
#include <unordered_map>
#include <variant>

#include "package/package.hpp"
#include "report/report.hpp"

namespace mosaic::sema {

namespace {

base::Span item_name_span(const front::Item& item) {
    if (const auto* fn = std::get_if<front::FnItem>(&item.data)) {
        return fn->name_span;
    }
    if (const auto* decl = std::get_if<front::StructItem>(&item.data)) {
        return decl->name_span;
    }
    if (const auto* decl = std::get_if<front::EnumItem>(&item.data)) {
        return decl->name_span;
    }
    if (const auto* decl = std::get_if<front::InterfaceItem>(&item.data)) {
        return decl->name_span;
    }
    if (const auto* decl = std::get_if<front::ConstItem>(&item.data)) {
        return decl->name_span;
    }
    if (const auto* decl = std::get_if<front::TypeAliasItem>(&item.data)) {
        return decl->name_span;
    }
    return {};
}

class Collector {
  public:
    Collector(Package& package, const base::Interner& interner, base::Diagnostics& diagnostics) :
        package_(package), interner_(interner), diagnostics_(diagnostics) {
    }

    void collect_unit(std::uint32_t unit) {
        unit_ = unit;
        const front::Ast& tree = ast();
        package_.item_defs[unit].assign(tree.items.size(), DefId{});

        for (const front::ItemId id : tree.item_lists[tree.module.items]) {
            collect_item(id);
        }
    }

  private:
    [[nodiscard]] const front::Ast& ast() const {
        return package_.ast(unit_);
    }

    [[nodiscard]] Site site(const Def& def) const {
        return Site{.file = package_.units[def.unit].file, .span = def.span};
    }

    [[nodiscard]] Site site(base::Span span) const {
        return Site{.file = package_.units[unit_].file, .span = span};
    }

    [[nodiscard]] std::string_view text(base::Symbol symbol) const {
        return interner_.resolve(symbol);
    }

    DefId add_def(Def def) {
        def.module = package_.unit_modules[unit_];
        def.unit = unit_;
        return package_.defs.add(def);
    }

    void collect_item(front::ItemId id) {
        const front::Item& item = ast().items[id];

        if (const auto* fn = std::get_if<front::FnItem>(&item.data)) {
            declare(id, item, DefKind::Fn, fn->name);
        } else if (const auto* sdecl = std::get_if<front::StructItem>(&item.data)) {
            collect_struct(declare(id, item, DefKind::Struct, sdecl->name), *sdecl);
        } else if (const auto* edecl = std::get_if<front::EnumItem>(&item.data)) {
            collect_enum(declare(id, item, DefKind::Enum, edecl->name), *edecl);
        } else if (const auto* idecl = std::get_if<front::InterfaceItem>(&item.data)) {
            collect_interface(declare(id, item, DefKind::Interface, idecl->name), *idecl);
        } else if (const auto* const_decl = std::get_if<front::ConstItem>(&item.data)) {
            declare(id, item, DefKind::Const, const_decl->name);
        } else if (const auto* tdecl = std::get_if<front::TypeAliasItem>(&item.data)) {
            declare(id, item, DefKind::TypeAlias, tdecl->name);
        } else if (const auto* xdecl = std::get_if<front::ExtendItem>(&item.data)) {
            collect_extend(add_item_def(id, item, DefKind::Extend, base::Symbol{}), *xdecl);
        }
    }

    DefId add_item_def(front::ItemId id, const front::Item& item, DefKind kind, base::Symbol name) {
        const DefId def = add_def(
            Def{
                .kind = kind,
                .is_pub = item.is_pub,
                .name = name,
                .item = id,
                .span = item.span,
                .name_span = item_name_span(item),
            }
        );
        package_.item_defs[unit_][id.value] = def;
        return def;
    }

    DefId declare(front::ItemId id, const front::Item& item, DefKind kind, base::Symbol name) {
        const DefId def = add_item_def(id, item, kind, name);

        ModuleInfo& module = package_.modules[package_.unit_modules[unit_]];
        const auto [slot, inserted] = module.items.try_emplace(name, def);
        if (inserted) {
            return def;
        }

        report_duplicate(
            diagnostics_,
            std::format("`{}` is already defined in module `{}`", text(name), text(module.path)),
            site(item.span),
            site(package_.defs[slot->second])
        );
        return def;
    }

    void collect_struct(DefId owner, const front::StructItem& decl) {
        seen_fields_.clear();

        for (const front::Field& field : ast().fields[decl.fields]) {
            const auto [slot, inserted] = seen_fields_.try_emplace(field.name, field.span);
            if (inserted) {
                continue;
            }

            report_duplicate(
                diagnostics_,
                std::format("field `{}` is already defined", text(field.name)),
                site(field.span),
                site(slot->second)
            );
        }

        for (const front::ItemId method : ast().item_lists[decl.methods]) {
            const DefId def = add_method(method, owner, false);
            if (def.valid()) {
                add_member(owner, def);
            }
        }
    }

    void collect_enum(DefId owner, const front::EnumItem& decl) {
        const bool is_pub = package_.defs[owner].is_pub;
        std::uint32_t index = 0;

        for (const front::Variant& variant : ast().variants[decl.variants]) {
            const DefId def = add_def(
                Def{
                    .kind = DefKind::Variant,
                    .is_pub = is_pub,
                    .name = variant.name,
                    .item = package_.defs[owner].item,
                    .parent = owner,
                    .index = index++,
                    .span = variant.span,
                    .name_span = variant.name_span,
                }
            );
            add_member(owner, def);
        }
    }

    void collect_interface(DefId owner, const front::InterfaceItem& decl) {
        for (const front::ItemId method : ast().item_lists[decl.methods]) {
            const DefId def = add_method(method, owner, true);
            if (def.valid()) {
                add_member(owner, def);
            }
        }
    }

    void collect_extend(DefId owner, const front::ExtendItem& decl) {
        for (const front::ItemId method : ast().item_lists[decl.methods]) {
            add_method(method, owner, false);
        }
    }

    DefId add_method(front::ItemId id, DefId parent, bool force_pub) {
        const front::Item& item = ast().items[id];
        const auto* fn = std::get_if<front::FnItem>(&item.data);
        if (fn == nullptr) {
            return DefId{};
        }

        const DefId def = add_def(
            Def{
                .kind = DefKind::Method,
                .is_pub = force_pub || item.is_pub,
                .name = fn->name,
                .item = id,
                .parent = parent,
                .span = item.span,
                .name_span = fn->name_span,
            }
        );
        package_.item_defs[unit_][id.value] = def;
        return def;
    }

    void add_member(DefId owner, DefId member) {
        const Def& def = package_.defs[member];
        const DefId first = package_.members.insert(owner, def.name, member);
        if (!first.valid()) {
            return;
        }

        report_duplicate(
            diagnostics_,
            std::format(
                "`{}` is already defined in `{}`",
                text(def.name),
                text(package_.defs[owner].name)
            ),
            site(def),
            site(package_.defs[first])
        );
    }

    Package& package_;
    const base::Interner& interner_;
    base::Diagnostics& diagnostics_;
    std::uint32_t unit_ = 0;
    std::unordered_map<base::Symbol, base::Span> seen_fields_;
};

}

void collect_symbols(
    Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics
) {
    Collector collector(package, interner, diagnostics);

    for (std::uint32_t unit = 0; unit < package.units.size(); ++unit) {
        collector.collect_unit(unit);
    }
}

}
