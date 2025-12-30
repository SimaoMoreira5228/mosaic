#include "check/conform.hpp"

#include <format>
#include <variant>

#include "types/errors.hpp"
#include "types/print.hpp"
#include "types/subst.hpp"

namespace mosaic::sema {

namespace {

constexpr std::size_t max_interface_depth = 8;

class ConformanceChecker {
  public:
    explicit ConformanceChecker(CheckContext& context) :
        ctx_(context), package_(context.resolved.package) {
    }

    void run() {
        for (std::uint32_t i = 0; i < package_.defs.size(); ++i) {
            const DefId id{i};
            const Def& def = package_.defs[id];

            if (def.kind == DefKind::Struct) {
                const auto& decl = std::get<front::StructItem>(item_of(def).data);
                check_list(id, def, decl.conforms);
            } else if (def.kind == DefKind::Extend && def.parent.valid()) {
                const auto& decl = std::get<front::ExtendItem>(item_of(def).data);
                check_list(def.parent, def, decl.conforms);
            }
        }
    }

  private:
    [[nodiscard]] const front::Item& item_of(const Def& def) const {
        return package_.ast(def.unit).items[def.item];
    }

    void error(const Def& site, base::Span span, std::string_view code, std::string message) {
        ctx_.diagnostics.error(code, package_.units[site.unit].file, span, std::move(message));
    }

    void check_list(DefId impl, const Def& site, front::List<front::TypeId> conforms) {
        const front::Ast& ast = package_.ast(site.unit);

        for (const front::TypeId conform : ast.type_lists[conforms]) {
            const DefId interface = ctx_.lowerer.bound_def(site.unit, conform);
            if (!interface.valid() || package_.defs[interface].kind != DefKind::Interface) {
                continue;
            }

            check_interface(impl, site, interface, ast.types[conform].span, 0);
        }
    }

    void check_interface(
        DefId impl,
        const Def& site,
        DefId interface,
        base::Span span,
        std::size_t depth
    ) {
        if (depth >= max_interface_depth) {
            return;
        }

        const Def& def = package_.defs[interface];
        const front::Ast& owner = package_.ast(def.unit);
        const auto& decl = std::get<front::InterfaceItem>(owner.items[def.item].data);

        for (const front::ItemId method : owner.item_lists[decl.methods]) {
            check_method(impl, site, interface, method, span);
        }

        for (const front::TypeId bound : owner.type_lists[decl.bounds]) {
            const DefId parent = ctx_.lowerer.bound_def(def.unit, bound);
            if (parent.valid() && package_.defs[parent].kind == DefKind::Interface) {
                check_interface(impl, site, parent, span, depth + 1);
            }
        }
    }

    void check_method(
        DefId impl,
        const Def& site,
        DefId interface,
        front::ItemId method,
        base::Span span
    ) {
        const Def& def = package_.defs[interface];
        const DefId required = package_.item_def(def.unit, method);
        const FnSig* wanted = ctx_.typed.sigs.fn(required);
        if (wanted == nullptr) {
            return;
        }

        const auto& decl = std::get<front::FnItem>(package_.ast(def.unit).items[method].data);
        if (decl.body.valid()) {
            return;
        }

        const std::string_view name = ctx_.interner.resolve(decl.name);
        const std::string_view impl_name = ctx_.interner.resolve(package_.defs[impl].name);
        const std::string_view interface_name = ctx_.interner.resolve(def.name);

        const DefId member = package_.members.find(impl, decl.name);
        const FnSig* actual = member.valid() && package_.defs[member].kind == DefKind::Method
            ? ctx_.typed.sigs.fn(member)
            : nullptr;

        if (actual == nullptr) {
            error(
                site,
                span,
                type_error::interface_missing,
                std::format(
                    "`{}` does not implement `{}` required by interface `{}`",
                    impl_name,
                    name,
                    interface_name
                )
            );
            return;
        }

        if (matches(*wanted, *actual)) {
            return;
        }

        error(
            site,
            span,
            type_error::interface_mismatch,
            std::format(
                "method `{}` of `{}` does not match its declaration in interface `{}`",
                name,
                impl_name,
                interface_name
            )
        );
    }

    [[nodiscard]] bool matches(const FnSig& wanted, const FnSig& actual) const {
        if (wanted.receiver != actual.receiver || wanted.is_static != actual.is_static) {
            return false;
        }
        if (wanted.generics.count != actual.generics.count) {
            return false;
        }

        const TypeTable& base = ctx_.typed.types;
        const auto expected = base.args(wanted.type);
        const auto found = base.args(actual.type);
        if (expected.size() != found.size()) {
            return false;
        }

        const Def& owner = package_.defs[wanted.owner];
        const auto& decl =
            std::get<front::InterfaceItem>(package_.ast(owner.unit).items[owner.item].data);
        if (wanted.generics.count > 0 || decl.generics.count > 0) {
            return true;
        }

        TypeTable scratch = TypeTable::overlay(base);
        Substitution subst(scratch);
        subst.bind_self(actual.self_type);

        for (std::size_t i = 0; i < expected.size(); ++i) {
            if (subst.apply(expected[i]) != found[i]) {
                return false;
            }
        }

        return subst.apply(base.ret(wanted.type)) == base.ret(actual.type);
    }

    CheckContext& ctx_;
    const Package& package_;
};

}

void check_conformance(CheckContext& context) {
    ConformanceChecker checker(context);
    checker.run();
}

}
