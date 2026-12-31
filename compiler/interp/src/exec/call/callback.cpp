#include <algorithm>
#include <vector>

#include "exec/machine.hpp"

namespace mosaic::interp {

FnRef Machine::resolve_fn_value(const Loc& value) {
    FnRef resolved;
    if (!value.ok) {
        return resolved;
    }

    const std::uint64_t id = memory_.load<std::uint64_t>(value.address);
    if (id == 0 || id > fn_refs_.size()) {
        fault("E-INTERP-CALL", "a callback value is not callable");
        return resolved;
    }
    return fn_refs_[id - 1];
}

void Machine::call_fn_ref(
    const FnRef& function,
    std::span<const std::uint64_t> args,
    std::uint64_t dest
) {
    if (!running() || !function.def.valid()) {
        return;
    }

    const std::uint32_t body = program_.body_of(function.def);
    if (body == no_body) {
        fault("E-INTERP-NO-BODY", "a callback has no body to run");
        return;
    }

    const std::vector<SubstEntry> subst(
        fn_substs_.begin() + function.first,
        fn_substs_.begin() + function.first + function.count
    );
    const Context saved = context();
    const std::size_t depth = frames_.size();
    if (!push_frame(body, subst, dest, mir::BlockId::none)) {
        return;
    }

    const Frame callee = frames_.back();
    const Plan& callee_plan = plans_.plan(callee.plan);
    for (std::size_t i = 0; i < args.size() && i < program_.body(body).arg_count; ++i) {
        const LocalSlot& slot = plans_.local(callee_plan, static_cast<std::uint32_t>(1 + i));
        memory_.store_sized(callee.base + slot.offset, layouts_.size_of(slot.type), args[i]);
        states_[callee.states + 1 + static_cast<std::uint32_t>(i)] = LocalState::Init;
    }
    sync();

    while (running() && frames_.size() > depth) {
        step();
    }
    if (running()) {
        restore(saved);
    }
}

void Machine::run_drop_value(RType type, std::uint64_t address) {
    if (!running() || !drops_.needs_drop(type)) {
        return;
    }

    const sema::DefId method = drops_.user_drop(type);
    if (method.valid()) {
        if (options_.paranoid) {
            ++user_drops_;
            if (memory_.is_dead(address, layouts_.size_of(type))) {
                fault("E-PARANOID-DOUBLE-DROP", "a value was dropped after it was already dropped");
                return;
            }
        }

        const std::uint32_t body = program_.body_of(method);
        if (body == no_body) {
            return;
        }

        const std::vector<SubstEntry> subst = drops_.drop_substitution(type, method);
        const Context saved = context();
        const std::size_t depth = frames_.size();
        if (!push_frame(body, subst, 0, mir::BlockId::none)) {
            return;
        }

        const Frame callee = frames_.back();
        const Plan& callee_plan = plans_.plan(callee.plan);
        const LocalSlot& slot = plans_.local(callee_plan, 1);
        const sema::TypeKind receiver = types_.kind(slot.type);
        if (receiver == sema::TypeKind::Ref || receiver == sema::TypeKind::RefMut) {
            memory_.store<std::uint64_t>(callee.base + slot.offset, address);
        } else {
            memory_.copy(callee.base + slot.offset, address, layouts_.size_of(slot.type));
        }
        states_[callee.states + 1] = LocalState::Init;
        sync();

        while (running() && frames_.size() > depth) {
            step();
        }
        if (running()) {
            restore(saved);
            if (options_.paranoid) {
                memory_.poison(address, layouts_.size_of(type));
            }
        }
        return;
    }

    const sema::TypeKind kind = types_.kind(type);
    if (kind == sema::TypeKind::Array) {
        const RType element = types_.inner(type);
        const std::uint32_t stride = layouts_.size_of(element);
        for (std::uint64_t i = types_.array_length(type); i > 0; --i) {
            run_drop_value(element, address + ((i - 1) * stride));
        }
        return;
    }

    const Layout layout = layouts_.of(type);
    if (!layout.ok() || layout.is_union) {
        return;
    }

    std::uint32_t variant = 0;
    if (layout.is_enum) {
        variant = static_cast<std::uint32_t>(memory_.load_sized(address, layout.tag_size));
    }
    if (variant >= layout.variants) {
        return;
    }

    for (std::uint32_t i = layouts_.field_count(layout, variant); i > 0; --i) {
        const Field field = layouts_.field(layout, variant, i - 1);
        run_drop_value(field.type, address + field.offset);
    }
}

}
