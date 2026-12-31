#include "emit/generator.hpp"

#include <algorithm>
#include <utility>
#include <variant>

namespace mosaic::cgen {

bool Generator::build_subst(mir::List<mir::TypeArg> args) {
    call_subst_.clear();

    for (const mir::TypeArg& arg : frame_.body->type_args[args]) {
        const sema::TypeNode node = frame_.body->types.node(arg.param);
        if (node.kind != sema::TypeKind::Param && node.kind != sema::TypeKind::ConstParam) {
            continue;
        }

        const RType type = convert(*frame_.body, arg.type, frame_.subst);
        if (!type.valid()) {
            return false;
        }
        call_subst_.push_back(SubstEntry{.unit = node.b, .index = node.a, .type = type});
    }

    std::ranges::sort(call_subst_);
    return true;
}

bool Generator::is_c_function(sema::DefId def) const {
    if (!def.valid() || def.value >= env_.package.defs.size()) {
        return false;
    }

    const sema::Def& data = env_.package.defs[def];
    if (data.kind != sema::DefKind::Fn && data.kind != sema::DefKind::Method) {
        return false;
    }
    if (data.unit >= env_.package.unit_modules.size()) {
        return false;
    }

    const sema::FnSig* sig = env_.typed.sigs.fn(def);
    if (sig == nullptr || sig->has_body) {
        return false;
    }
    if (sig->is_extern_c) {
        return true;
    }

    const sema::ModuleId module = env_.package.unit_modules[data.unit];
    if (module.value >= env_.package.modules.size()) {
        return false;
    }
    return env_.package.modules[module].path.value != 0 &&
        env_.interner.resolve(env_.package.modules[module].path).starts_with("c.h");
}

void Generator::remap_method_subst(sema::DefId declared, sema::DefId found) {
    const sema::FnSig* from = env_.typed.sigs.fn(declared);
    const sema::FnSig* to = env_.typed.sigs.fn(found);
    if (from == nullptr || to == nullptr || from->generics.count == 0 || to->generics.count == 0) {
        return;
    }

    std::vector<SubstEntry> remapped;
    remapped.reserve(call_subst_.size());
    for (const SubstEntry& entry : call_subst_) {
        const bool inside = entry.unit == from->unit && entry.index >= from->generics.start &&
            entry.index < from->generics.start + from->generics.count;
        if (!inside) {
            remapped.push_back(entry);
            continue;
        }

        const std::uint32_t offset = entry.index - from->generics.start;
        if (offset < to->generics.count) {
            remapped.push_back(
                SubstEntry{
                    .unit = to->unit,
                    .index = to->generics.start + offset,
                    .type = entry.type,
                }
            );
        }
    }

    call_subst_ = std::move(remapped);
}

void Generator::bind_extend_generics(sema::DefId method, RType receiver) {
    const sema::FnSig* sig = env_.typed.sigs.fn(method);
    if (sig == nullptr || !sig->self_type.valid()) {
        return;
    }

    types_.bind_params(env_.typed.types, sig->self_type, receiver, call_subst_);
}

std::uint32_t Generator::resolve_method(sema::DefId def, RType receiver) {
    RType type = receiver;
    while (types_.kind(type) == sema::TypeKind::Ref ||
           types_.kind(type) == sema::TypeKind::RefMut) {
        type = types_.inner(type);
    }

    const sema::TypeKind kind = types_.kind(type);
    const sema::DefId head = kind == sema::TypeKind::Adt ? sema::DefId{types_.node(type).a}
                                                         : env_.typed.prelude.def_of(kind);
    if (!head.valid()) {
        return no_body;
    }

    const sema::Def& method = env_.package.defs[def];
    const sema::DefId found = env_.package.members.find(head, method.name);
    if (!found.valid() || found.value >= by_def_.size()) {
        return no_body;
    }

    remap_method_subst(def, found);
    bind_extend_generics(found, type);

    const sema::FnSig* declared = env_.typed.sigs.fn(def);
    if (declared != nullptr && declared->owner.valid()) {
        const sema::Def& owner_def = env_.package.defs[declared->owner];
        if (owner_def.kind == sema::DefKind::Interface) {
            const auto& decl = std::get<front::InterfaceItem>(
                env_.package.ast(owner_def.unit).items[owner_def.item].data
            );
            const auto conformance = env_.typed.sigs.conformance_args(head, declared->owner);
            bool changed = false;
            for (std::uint32_t i = 0; i < decl.generics.count && i < conformance.size(); ++i) {
                const std::uint32_t interface_unit = owner_def.unit;
                const std::uint32_t interface_index = decl.generics.start + i;
                RType concrete;
                bool known = false;
                for (const SubstEntry& entry : call_subst_) {
                    if (entry.unit == interface_unit && entry.index == interface_index) {
                        concrete = entry.type;
                        known = true;
                        break;
                    }
                }
                if (!known) {
                    continue;
                }

                const sema::TypeNode target = env_.typed.types.node(conformance[i]);
                if (target.kind != sema::TypeKind::Param) {
                    continue;
                }
                bool replaced = false;
                for (SubstEntry& entry : call_subst_) {
                    if (entry.unit == target.b && entry.index == target.a) {
                        entry.type = concrete;
                        replaced = true;
                        changed = true;
                        break;
                    }
                }
                if (!replaced) {
                    call_subst_.push_back(
                        SubstEntry{.unit = target.b, .index = target.a, .type = concrete}
                    );
                    changed = true;
                }
            }
            if (changed) {
                std::ranges::sort(call_subst_);
            }
        }
    }
    return by_def_[found.value];
}

std::uint32_t Generator::drop_body(RType type) const {
    const sema::DefId found = drops_.user_drop(type);
    return found.valid() && found.value < by_def_.size() ? by_def_[found.value] : no_body;
}

std::expected<void, Error> emit_c(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources,
    const Options& options,
    std::string& out
) {
    Generator generator(mir, env, sources, options);
    return generator.run(out);
}

std::expected<void, Error> emit_c_modules(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources,
    const Options& options,
    SplitC& out
) {
    Generator generator(mir, env, sources, options);
    return generator.run(out);
}

std::expected<void, Error> emit_test_c_modules(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources,
    const Options& options,
    SplitC& out
) {
    Generator generator(mir, env, sources, options, true);
    return generator.run(out);
}

}
