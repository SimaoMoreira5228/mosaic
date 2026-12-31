#include <format>
#include <span>
#include <utility>
#include <variant>

#include "report/report.hpp"
#include "resolve/item/resolver.hpp"

namespace mosaic::sema {

struct Resolver::ItemVisitor {
    Resolver& resolver;
    front::ItemId id;

    void operator()(const front::FnItem& fn) const {
        resolver.resolve_fn(id, fn);
    }

    void operator()(const front::StructItem& decl) const {
        resolver.resolve_struct(id, decl);
    }

    void operator()(const front::EnumItem& decl) const {
        resolver.resolve_enum(id, decl);
    }

    void operator()(const front::InterfaceItem& decl) const {
        resolver.resolve_interface(id, decl);
    }

    void operator()(const front::ExtendItem& decl) const {
        resolver.resolve_extend(id, decl);
    }

    void operator()(const front::ConstItem& decl) const {
        resolver.begin_body();
        resolver.resolve_type(decl.type);
        resolver.resolve_expr(decl.value);
        resolver.finish_body(id);
    }

    void operator()(const front::TypeAliasItem& decl) const {
        resolver.begin_body();
        resolver.resolve_type(decl.aliased);
        resolver.finish_body(id);
    }

    void operator()(const front::TestItem& decl) const {
        resolver.begin_body();
        resolver.resolve_expr(decl.body);
        resolver.finish_body(id);
    }

    void operator()(const front::ErrorItem&) const {
    }
};

UnitResolution resolve_unit(
    const Package& package,
    std::uint32_t unit,
    const base::Interner& interner,
    base::Diagnostics& diagnostics
) {
    UnitResolution out;
    out.prepare(package.ast(unit));

    Resolver resolver(package, unit, interner, out, diagnostics);
    resolver.resolve_all();
    return out;
}

Resolver::Resolver(
    const Package& package,
    std::uint32_t unit,
    const base::Interner& interner,
    UnitResolution& out,
    base::Diagnostics& diagnostics
) :
    package_(package), unit_(unit), module_(package.unit_modules[unit]), interner_(interner),
    out_(out), diagnostics_(diagnostics) {
}

void Resolver::error(std::string_view code, base::Span span, std::string message) {
    diagnostics_.error(code, file(), span, std::move(message));
}

void Resolver::resolve_all() {
    for (const front::ItemId id : ast().item_lists[ast().module.items]) {
        resolve_item(id);
    }

    out_.sort_closures();
}

void Resolver::resolve_item(front::ItemId id) {
    std::visit(ItemVisitor{.resolver = *this, .id = id}, ast().items[id].data);
}

void Resolver::begin_body() {
    scope_.clear();
    depth_reported_ = false;
}

void Resolver::finish_body(front::ItemId owner) {
    const auto& locals = scope_.locals();

    out_.bodies[owner.value] = LocalRange{
        .start = static_cast<std::uint32_t>(out_.locals.size()),
        .count = static_cast<std::uint32_t>(locals.size()),
    };
    out_.locals.insert(out_.locals.end(), locals.begin(), locals.end());
    scope_.clear();
}

void Resolver::declare_generics(front::List<front::GenericParam> generics) {
    const auto params = ast().generic_params[generics];

    for (std::uint32_t i = 0; i < params.size(); ++i) {
        generics_.push_back(GenericEntry{.name = params[i].name, .index = generics.start + i});
    }
}

void Resolver::resolve_bounds(front::List<front::GenericParam> generics) {
    for (const front::GenericParam& param : ast().generic_params[generics]) {
        if (param.is_const) {
            resolve_type(param.type);
        } else {
            resolve_types(param.bounds);
        }
    }
}

std::uint32_t Resolver::bind_local(
    base::Symbol name,
    base::Span span,
    base::Span name_span,
    LocalKind kind,
    bool is_mut
) {
    return scope_.bind(
        LocalDef{
            .name = name,
            .span = span,
            .kind = kind,
            .is_mut = is_mut,
            .name_span = name_span,
        }
    );
}

void Resolver::bind_params(front::List<front::Param> params) {
    const auto list = ast().params[params];
    for (const front::Param& param : list) {
        resolve_type(param.type);
        if (param.default_value.valid()) {
            resolve_expr(param.default_value);
        }
    }

    for (const front::Param& param : list) {
        const std::uint32_t first = scope_.lookup_current(param.name);
        if (first != Resolution::none) {
            report_duplicate(
                diagnostics_,
                std::format("parameter `{}` is already defined", text(param.name)),
                Site{.file = file(), .span = param.span},
                Site{.file = file(), .span = scope_.local(first).span}
            );
            continue;
        }

        bind_local(param.name, param.span, param.name_span, LocalKind::Param, false);
    }
}

void Resolver::resolve_fn(front::ItemId id, const front::FnItem& fn) {
    const std::size_t generic_mark = generics_.size();
    const SelfContext saved = self_;
    if (fn.receiver == front::Receiver::None) {
        self_.fields_owner = DefId{};
    }

    begin_body();
    declare_generics(fn.generics);
    resolve_bounds(fn.generics);

    scope_.push();
    if (fn.receiver != front::Receiver::None) {
        const bool is_mut = fn.receiver == front::Receiver::RefMut;
        bind_local(
            package_.names.self_value,
            ast().items[id].span,
            {},
            LocalKind::Receiver,
            is_mut
        );
    }
    bind_params(fn.params);
    resolve_type(fn.ret);
    resolve_expr(fn.body);
    scope_.pop();

    finish_body(id);
    generics_.resize(generic_mark);
    self_ = saved;
}

void Resolver::resolve_methods(std::span<const front::ItemId> methods) {
    for (const front::ItemId method : methods) {
        resolve_item(method);
    }
}

void Resolver::resolve_fields(std::span<const front::Field> fields) {
    for (const front::Field& field : fields) {
        resolve_type(field.type);
    }
}

void Resolver::resolve_struct(front::ItemId id, const front::StructItem& decl) {
    const DefId def = package_.item_def(unit_, id);
    const std::size_t generic_mark = generics_.size();
    const SelfContext saved = self_;
    self_ = SelfContext{.active = true, .type = def, .fields_owner = def};

    begin_body();
    declare_generics(decl.generics);
    resolve_bounds(decl.generics);
    resolve_types(decl.conforms);
    resolve_fields(ast().fields[decl.fields]);
    finish_body(id);

    resolve_methods(ast().item_lists[decl.methods]);

    generics_.resize(generic_mark);
    self_ = saved;
}

void Resolver::resolve_enum(front::ItemId id, const front::EnumItem& decl) {
    const DefId def = package_.item_def(unit_, id);
    const std::size_t generic_mark = generics_.size();
    const SelfContext saved = self_;
    self_ = SelfContext{.active = true, .type = def, .fields_owner = DefId{}};

    begin_body();
    declare_generics(decl.generics);
    resolve_bounds(decl.generics);
    resolve_types(decl.conforms);

    for (const front::Variant& variant : ast().variants[decl.variants]) {
        resolve_types(variant.elements);
        resolve_fields(ast().fields[variant.fields]);
    }
    finish_body(id);

    generics_.resize(generic_mark);
    self_ = saved;
}

void Resolver::resolve_interface(front::ItemId id, const front::InterfaceItem& decl) {
    const DefId def = package_.item_def(unit_, id);
    const std::size_t generic_mark = generics_.size();
    const SelfContext saved = self_;
    self_ = SelfContext{.active = true, .type = def, .fields_owner = DefId{}};

    begin_body();
    declare_generics(decl.generics);
    resolve_bounds(decl.generics);
    resolve_types(decl.bounds);
    finish_body(id);

    resolve_methods(ast().item_lists[decl.methods]);

    generics_.resize(generic_mark);
    self_ = saved;
}

void Resolver::resolve_extend(front::ItemId id, const front::ExtendItem& decl) {
    const std::size_t generic_mark = generics_.size();

    begin_body();
    declare_generics(decl.generics);
    resolve_bounds(decl.generics);
    resolve_type(decl.target);
    resolve_types(decl.conforms);
    finish_body(id);

    const Resolution target = decl.target.valid() ? out_.of(decl.target) : Resolution{};
    const bool is_def = target.kind == ResKind::Item || target.kind == ResKind::Builtin;
    const DefId def = is_def ? DefId{target.id} : DefId{};
    const bool is_struct = is_def && package_.defs[def].kind == DefKind::Struct;

    const SelfContext saved = self_;
    self_ = SelfContext{
        .active = true,
        .type = def,
        .fields_owner = is_struct ? def : DefId{},
    };

    resolve_methods(ast().item_lists[decl.methods]);
    generics_.resize(generic_mark);
    self_ = saved;
}

}
