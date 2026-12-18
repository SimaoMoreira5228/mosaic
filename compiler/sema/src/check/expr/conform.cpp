#include "check/expr/conform.hpp"

#include <format>
#include <span>
#include <variant>

#include "types/core/errors.hpp"
#include "types/lower/subst.hpp"
#include "types/print/print.hpp"

namespace mosaic::sema {

namespace {

constexpr std::size_t max_interface_depth = 8;

class ConformanceChecker {
  public:
    explicit ConformanceChecker(CheckContext& context) :
        ctx_(context), package_(context.resolved.package) {
    }

    void run() {
        for (const FromImpl& impl : ctx_.typed.sigs.froms()) {
            check_from(impl);
        }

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
            if (interface.valid() && interface == ctx_.typed.prelude.from_interface) {
                check_from_arity(site, conform);
                continue;
            }

            if (!interface.valid()) {
                continue;
            }

            if (package_.defs[interface].kind == DefKind::Builtin) {
                check_builtin_interface(impl, site, interface, ast.types[conform].span);
                continue;
            }

            if (package_.defs[interface].kind != DefKind::Interface) {
                continue;
            }

            const auto args = ctx_.typed.sigs.conformance_args(impl, interface);
            check_interface(impl, site, interface, args, ast.types[conform].span, 0);
        }
    }

    void check_from_arity(const Def& site, front::TypeId conform) {
        const front::Ast& ast = package_.ast(site.unit);
        const auto* path = std::get_if<front::PathType>(&ast.types[conform].data);
        const std::size_t count = path != nullptr ? ast.type_lists[path->generics].size() : 0;

        if (count != 1) {
            error(
                site,
                ast.types[conform].span,
                type_error::generic_arity,
                "`From` takes exactly one type argument, the type it converts from"
            );
        }
    }

    void check_from(const FromImpl& impl) {
        const Def& site = package_.defs[impl.target];
        const std::string_view target_name = ctx_.interner.resolve(site.name);

        const FnSig* sig = impl.method.valid() ? ctx_.typed.sigs.fn(impl.method) : nullptr;
        if (sig == nullptr) {
            error(
                site,
                impl.span,
                type_error::interface_missing,
                std::format("`{}` does not implement `from` required by `From`", target_name)
            );
            return;
        }

        const TypeTable& types = ctx_.typed.types;
        const auto params = types.args(sig->type);
        const bool shape = sig->is_static && params.size() == 1 && params[0] == impl.source &&
            sig->self_type.valid() && types.ret(sig->type) == sig->self_type;
        if (shape) {
            return;
        }

        error(
            site,
            impl.span,
            type_error::interface_mismatch,
            std::format(
                "`from` of `{}` must be `static fn from(e: {}) -> {}`",
                target_name,
                type_name(ctx_.typed, package_, ctx_.interner, impl.source),
                target_name
            )
        );
    }

    void check_builtin_interface(DefId impl, const Def& site, DefId interface, base::Span span) {
        if (package_.defs[impl].kind == DefKind::Builtin) {
            return;
        }

        const std::string_view interface_name =
            ctx_.interner.resolve(package_.defs[interface].name);
        const InterfaceClass cls = ctx_.typed.prelude.interface_of(interface);

        if (cls == InterfaceClass::Detached) {
            error(
                site,
                span,
                type_error::not_detached,
                "`Detached` is a structural marker and cannot be implemented explicitly"
            );
            return;
        }

        std::string_view methods[2];
        std::size_t count = 0;
        bool ordered = false;

        if (cls == InterfaceClass::Arithmetic) {
            if (interface_name == "Add") {
                methods[count++] = "add";
            } else if (interface_name == "Sub") {
                methods[count++] = "sub";
            } else if (interface_name == "Mul") {
                methods[count++] = "mul";
            } else if (interface_name == "Div") {
                methods[count++] = "div";
            } else if (interface_name == "Rem") {
                methods[count++] = "rem";
            }
        } else if (cls == InterfaceClass::Ordered) {
            methods[count++] = "lt";
            methods[count++] = "le";
            ordered = true;
        }

        const std::string_view impl_name = ctx_.interner.resolve(package_.defs[impl].name);
        TypeTable& types = ctx_.typed.types;
        const TypeRef boolean = TypeTable::primitive(TypeKind::Bool);

        for (std::size_t i = 0; i < count; ++i) {
            const std::string_view method_name = methods[i];
            const auto symbol = ctx_.interner.find(method_name);
            if (!symbol) {
                continue;
            }

            const DefId member = package_.members.find(impl, *symbol);
            const FnSig* sig = member.valid() ? ctx_.typed.sigs.fn(member) : nullptr;

            if (sig == nullptr) {
                error(
                    site,
                    span,
                    type_error::interface_missing,
                    std::format(
                        "`{}` does not implement `{}` required by interface `{}`",
                        impl_name,
                        method_name,
                        interface_name
                    )
                );
                continue;
            }

            const auto params = types.args(sig->type);
            const bool matches = ordered
                ? sig->receiver == front::Receiver::Ref && !sig->is_static && params.size() == 1 &&
                    params[0] == types.ref(sig->self_type, false) && types.ret(sig->type) == boolean
                : sig->receiver == front::Receiver::Value && !sig->is_static &&
                    params.size() == 1 && params[0] == sig->self_type &&
                    types.ret(sig->type) == sig->self_type;

            if (matches) {
                continue;
            }

            const std::string expected = ordered
                ? std::format("`fn {}(&self, other: &Self) -> bool`", method_name)
                : std::format("`fn {}(self, other: Self) -> Self`", method_name);

            error(
                site,
                span,
                type_error::interface_mismatch,
                std::format(
                    "method `{}` of `{}` must be {} to satisfy `{}`",
                    method_name,
                    impl_name,
                    expected,
                    interface_name
                )
            );
        }
    }

    void check_interface(
        DefId impl,
        const Def& site,
        DefId interface,
        std::span<const TypeRef> interface_args,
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
            check_method(impl, site, interface, interface_args, method, span);
        }

        for (const front::TypeId bound : owner.type_lists[decl.bounds]) {
            const DefId parent = ctx_.lowerer.bound_def(def.unit, bound);
            if (parent.valid() && package_.defs[parent].kind == DefKind::Interface) {
                std::vector<TypeRef> parent_args;
                const auto* path = std::get_if<front::PathType>(&owner.types[bound].data);
                if (path != nullptr) {
                    Substitution subst(ctx_.typed.types);
                    subst.add(def.unit, decl.generics.start, interface_args);
                    for (const front::TypeId arg : owner.type_lists[path->generics]) {
                        parent_args.push_back(subst.apply(ctx_.typed.units[def.unit].of(arg)));
                    }
                }
                check_interface(impl, site, parent, parent_args, span, depth + 1);
            }
        }
    }

    void check_method(
        DefId impl,
        const Def& site,
        DefId interface,
        std::span<const TypeRef> interface_args,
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

        if (matches(*wanted, *actual, interface_args)) {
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

    [[nodiscard]] bool matches(
        const FnSig& wanted,
        const FnSig& actual,
        std::span<const TypeRef> interface_args
    ) const {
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
        const bool args_known = interface_args.size() == decl.generics.count;
        if (!args_known) {
            return false;
        }

        TypeTable scratch = TypeTable::overlay(base);
        Substitution subst(scratch);
        subst.bind_self(actual.self_type);
        std::vector<TypeRef> method_args;
        method_args.reserve(actual.generics.count);
        for (std::uint32_t i = 0; i < actual.generics.count; ++i) {
            method_args.push_back(scratch.param(actual.unit, actual.generics.start + i));
        }
        subst.add(wanted.unit, wanted.generics.start, method_args);
        if (decl.generics.count > 0) {
            subst.add(owner.unit, decl.generics.start, interface_args);
        }

        const front::Ast& wanted_ast = package_.ast(wanted.unit);
        const front::Ast& actual_ast = package_.ast(actual.unit);
        const auto wanted_generics = wanted_ast.generic_params[wanted.generics];
        const auto actual_generics = actual_ast.generic_params[actual.generics];
        for (std::size_t i = 0; i < actual_generics.size(); ++i) {
            const auto required = actual_ast.type_lists[actual_generics[i].bounds];
            const auto offered = wanted_ast.type_lists[wanted_generics[i].bounds];
            for (const front::TypeId actual_bound : required) {
                bool matched = false;
                const DefId actual_def = ctx_.lowerer.bound_def(actual.unit, actual_bound);
                const auto* actual_path =
                    std::get_if<front::PathType>(&actual_ast.types[actual_bound].data);
                for (const front::TypeId wanted_bound : offered) {
                    const DefId wanted_def = ctx_.lowerer.bound_def(wanted.unit, wanted_bound);
                    const auto* wanted_path =
                        std::get_if<front::PathType>(&wanted_ast.types[wanted_bound].data);
                    if (!actual_def.valid() || actual_def != wanted_def || actual_path == nullptr ||
                        wanted_path == nullptr) {
                        continue;
                    }
                    const auto actual_args = actual_ast.type_lists[actual_path->generics];
                    const auto wanted_args = wanted_ast.type_lists[wanted_path->generics];
                    if (actual_args.size() != wanted_args.size()) {
                        continue;
                    }
                    matched = true;
                    for (std::size_t j = 0; j < actual_args.size(); ++j) {
                        if (subst.apply(ctx_.typed.units[wanted.unit].of(wanted_args[j])) !=
                            ctx_.typed.units[actual.unit].of(actual_args[j])) {
                            matched = false;
                            break;
                        }
                    }
                    if (matched) {
                        break;
                    }
                }
                if (!matched) {
                    return false;
                }
            }
        }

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
