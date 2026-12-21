#include <algorithm>
#include <format>
#include <variant>

#include "def/builtin.hpp"
#include "exec/machine.hpp"

namespace mosaic::interp {

namespace {

constexpr std::size_t max_depth = 200000;
constexpr std::size_t callee_slot = 4;
constexpr std::size_t argument_slot = 2;

}

bool Machine::push_frame(
    std::uint32_t body,
    std::span<const SubstEntry> subst,
    std::uint64_t dest,
    std::uint32_t resume
) {
    if (frames_.size() >= max_depth) {
        raise_named("stack_overflow", "the interpreter call stack is exhausted");
        return false;
    }

    std::string error;
    const std::optional<std::uint32_t> id = plans_.find_or_create(body, subst, error);
    if (!id) {
        fault("E-INTERP-TYPE", error);
        return false;
    }

    const Plan& callee = plans_.plan(*id);
    const std::uint64_t mark = stack_mark();
    const std::uint64_t base = allocate_stack(callee.size, frame_align);
    if (base == 0) {
        raise_named("stack_overflow", "the interpreter stack is exhausted");
        return false;
    }

    const auto states = static_cast<std::uint32_t>(states_.size());
    states_.resize(states + program_.body(body).locals.size(), LocalState::Uninit);

    frames_.push_back(
        Frame{
            .body = body,
            .plan = *id,
            .block = mir::Body::entry.value,
            .stmt = 0,
            .states = states,
            .base = base,
            .mark = mark,
            .dest = dest,
            .resume = resume,
        }
    );
    return true;
}

void Machine::exec_call(const mir::Call& call) {
    const bool direct = call.callee.kind == mir::CalleeKind::Direct;
    if (direct && program_.env().package.defs[call.callee.def].kind == sema::DefKind::Builtin) {
        exec_print(call);
        if (running()) {
            exec_goto(call.target);
        }
        return;
    }

    if (direct) {
        const sema::FnSig* sig = program_.env().typed.sigs.fn(call.callee.def);
        const ForeignCall* foreign = find_foreign(call.callee.def);
        if (sig != nullptr && !sig->has_body && foreign != nullptr) {
            exec_foreign_call(call, *foreign);
            return;
        }
    }

    CallTarget target;
    const bool resolved = direct ? resolve_direct(call, target) : resolve_indirect(call, target);
    if (!resolved) {
        return;
    }

    const Loc dest = place_loc(call.dest);
    if (!dest.ok) {
        return;
    }

    if (target.bitfield) {
        exec_bitfield(call, target);
        return;
    }

    if (!push_frame(target.body, call_subst_, dest.address, call.target.value)) {
        return;
    }

    if (!copy_arguments(call, target)) {
        return;
    }

    mark_assigned(call.dest);
    sync();
}

bool Machine::resolve_direct(const mir::Call& call, CallTarget& target) {
    if (!build_subst(call.callee.type_args)) {
        return false;
    }

    target.def = call.callee.def;
    target.body = program_.body_of(call.callee.def);
    if (target.body != no_body) {
        return true;
    }

    const sema::FnSig* sig = program_.env().typed.sigs.fn(target.def);
    if (sig != nullptr && sig->bitfield.has_value()) {
        target.bitfield = true;
        return true;
    }

    return resolve_method(call, target);
}

bool Machine::resolve_method(const mir::Call& call, CallTarget& target) {
    const sema::Package& package = program_.env().package;
    const std::span<const mir::Operand> args = body_->operands_of(call.args);

    const auto bind_interface_generics = [&](sema::DefId declared,
                                             sema::DefId found,
                                             sema::DefId head) {
        const sema::FnSig* declared_sig = program_.env().typed.sigs.fn(declared);
        if (declared_sig == nullptr || !declared_sig->owner.valid()) {
            return;
        }
        const sema::Def& owner_def = package.defs[declared_sig->owner];
        if (owner_def.kind != sema::DefKind::Interface) {
            return;
        }

        const auto& decl =
            std::get<front::InterfaceItem>(package.ast(owner_def.unit).items[owner_def.item].data);
        const auto conformance =
            program_.env().typed.sigs.conformance_args(head, declared_sig->owner);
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

            const sema::TypeNode bind_target = program_.env().typed.types.node(conformance[i]);
            if (bind_target.kind != sema::TypeKind::Param) {
                continue;
            }
            bool replaced = false;
            for (SubstEntry& entry : call_subst_) {
                if (entry.unit == bind_target.b && entry.index == bind_target.a) {
                    entry.type = concrete;
                    replaced = true;
                    changed = true;
                    break;
                }
            }
            if (!replaced) {
                call_subst_.push_back(
                    SubstEntry{.unit = bind_target.b, .index = bind_target.a, .type = concrete}
                );
                changed = true;
            }
        }
        if (changed) {
            std::ranges::sort(call_subst_);
        }
        static_cast<void>(found);
    };

    const auto resolve_for_type = [&](RType receiver_type) {
        RType type = receiver_type;
        while (types_.kind(type) == sema::TypeKind::Ref ||
               types_.kind(type) == sema::TypeKind::RefMut) {
            type = types_.inner(type);
        }

        const sema::TypeKind kind = types_.kind(type);
        const sema::DefId head = kind == sema::TypeKind::Adt
            ? sema::DefId{types_.node(type).a}
            : program_.env().typed.prelude.def_of(kind);
        if (!head.valid()) {
            return;
        }

        const sema::Def& method = package.defs[target.def];
        const sema::DefId found = package.members.find(head, method.name);
        target.body = program_.body_of(found);
        if (target.body == no_body) {
            return;
        }
        remap_method_subst(target.def, found);
        bind_extend_generics(found, type);
        bind_interface_generics(target.def, found, head);
        target.def = found;
    };

    if (call.callee.self_type.valid()) {
        const RType self_type =
            types_.convert(body_->types, call.callee.self_type, plans_.subst_of(plan()));
        if (self_type.valid()) {
            resolve_for_type(self_type);
        }
    } else if (!args.empty() && args[0].kind != mir::OperandKind::Constant) {
        const Loc receiver = place_loc(args[0].place);
        if (receiver.ok) {
            resolve_for_type(receiver.type);
        }
    }

    if (target.body != no_body) {
        return true;
    }

    const std::string_view name = program_.env().interner.resolve(package.defs[target.def].name);
    fault(
        "E-INTERP-NO-BODY",
        std::format("`{}` has no body to run (extern or interface method)", name)
    );
    return false;
}

void Machine::bind_extend_generics(sema::DefId method, RType receiver) {
    const sema::FnSig* sig = program_.env().typed.sigs.fn(method);
    if (sig == nullptr || !sig->self_type.valid()) {
        return;
    }

    types_.bind_params(program_.env().typed.types, sig->self_type, receiver, call_subst_);
}

void Machine::remap_method_subst(sema::DefId declared, sema::DefId found) {
    const sema::FnSig* from = program_.env().typed.sigs.fn(declared);
    const sema::FnSig* to = program_.env().typed.sigs.fn(found);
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

bool Machine::resolve_indirect(const mir::Call& call, CallTarget& target) {
    const Loc callee = operand_loc(call.callee.value, callee_slot);
    if (!callee.ok) {
        return false;
    }

    RType type = callee.type;
    std::uint64_t address = callee.address;
    if (types_.kind(type) == sema::TypeKind::Ref || types_.kind(type) == sema::TypeKind::RefMut) {
        address = memory_.load<std::uint64_t>(address);
        type = types_.inner(type);
    }

    if (types_.kind(type) == sema::TypeKind::Closure) {
        const std::uint32_t closure = types_.node(type).a;
        const sema::ClosureInfo& info = program_.env().typed.closures.info(closure);
        target.body = program_.body_of_closure(closure);
        target.closure_env = address;
        target.has_env = true;
        target.closure_owned_env = info.consumes_captures();
        call_subst_ = types_.closure_subst(type);

        if (target.body == no_body) {
            fault("E-INTERP-NO-BODY", "this closure has no lowered body");
            return false;
        }
        return true;
    }

    if (!sema::is_fn_signature(types_.kind(type))) {
        fault("E-INTERP-CALL", "an indirect call through a value that is not callable");
        return false;
    }

    const auto id = memory_.load<std::uint64_t>(address);
    if (id == 0 || id > fn_refs_.size()) {
        fault("E-INTERP-CALL", "call through a null function pointer");
        return false;
    }

    const FnRef ref = fn_refs_[id - 1];
    const auto entries = std::span<const SubstEntry>(fn_substs_).subspan(ref.first, ref.count);
    call_subst_.assign(entries.begin(), entries.end());

    target.def = ref.def;
    target.body = program_.body_of(ref.def);
    if (target.body != no_body) {
        return true;
    }
    return resolve_method(call, target);
}

bool Machine::copy_arguments(const mir::Call& call, const CallTarget& target) {
    const Frame callee = frames_.back();
    const Plan& callee_plan = plans_.plan(callee.plan);
    const std::span<const mir::Operand> args = body_->operands_of(call.args);
    const mir::Body& callee_body = program_.body(callee.body);

    const std::size_t extra = target.has_env ? 1 : 0;
    if (callee_body.arg_count != args.size() + extra) {
        fault("E-INTERP-ARITY", "a call passes the wrong number of arguments");
        return false;
    }

    if (target.has_env) {
        const LocalSlot& slot = plans_.local(callee_plan, 1);
        if (target.closure_owned_env) {
            memory_
                .copy(callee.base + slot.offset, target.closure_env, layouts_.size_of(slot.type));
        } else {
            memory_.store<std::uint64_t>(callee.base + slot.offset, target.closure_env);
        }
        states_[callee.states + 1] = LocalState::Init;
    }

    for (std::size_t i = 0; i < args.size(); ++i) {
        const Loc source = operand_loc(args[i], argument_slot);
        if (!source.ok) {
            return false;
        }

        const auto index = static_cast<std::uint32_t>(1 + extra + i);
        const LocalSlot& slot = plans_.local(callee_plan, index);
        memory_.copy(callee.base + slot.offset, source.address, layouts_.size_of(slot.type));
        states_[callee.states + index] = LocalState::Init;
    }
    return true;
}

void Machine::exec_return() {
    const Frame done = frames_.back();
    if (frames_.size() == 1) {
        if (worker_) {
            const LocalSlot& result = plans_.local(plans_.plan(done.plan), 0);
            if (done.dest != 0) {
                memory_.copy(done.dest, done.base + result.offset, layouts_.size_of(result.type));
            }
            status_ = Status::Exited;
            return;
        }
        finish_main(done);
        return;
    }

    const LocalSlot& result = plans_.local(plans_.plan(done.plan), 0);
    if (done.dest != 0) {
        memory_.copy(done.dest, done.base + result.offset, layouts_.size_of(result.type));
    }

    release_stack(done.mark);
    states_.resize(done.states);
    frames_.pop_back();

    if (done.resume != mir::BlockId::none) {
        Frame& caller = frames_.back();
        caller.block = done.resume;
        caller.stmt = 0;
    }
    sync();
}

void Machine::finish_main(const Frame& done) {
    const LocalSlot& result = plans_.local(plans_.plan(done.plan), 0);
    const Loc value{.address = done.base + result.offset, .type = result.type, .ok = true};
    const sema::TypeKind kind = types_.kind(result.type);

    exit_code_ = 0;
    if (sema::is_integer(kind)) {
        constexpr std::uint64_t byte_mask = 0xFF;
        exit_code_ = static_cast<int>(load_scalar(value) & byte_mask);
    } else if (kind == sema::TypeKind::Adt && is_error_variant(value)) {
        streams_.err << "error: `main` returned an error\n";
        exit_code_ = exit_main_error;
    }

    status_ = Status::Exited;
    streams_.out.flush();
}

bool Machine::is_error_variant(const Loc& value) {
    const sema::Typed& typed = program_.env().typed;
    const sema::DefId def{types_.node(value.type).a};
    if (def != typed.prelude.result) {
        return false;
    }

    const sema::AdtInfo* info = typed.adts.find(def);
    const auto err = program_.env().interner.find("Err");
    if (info == nullptr || !err) {
        return false;
    }

    const Layout layout = layouts_.of(value.type);
    const auto tag = memory_.load_sized(value.address, layout.tag_size);
    const auto variants = typed.adts.variants_of(*info);
    return tag < variants.size() && variants[tag].name == *err;
}

void Machine::exec_drop(const mir::DropIfAvailable& drop) {
    const std::size_t depth = frames_.size();
    const bool resuming = !pending_drops_.empty() && pending_drops_.back().depth == depth;

    if (!resuming) {
        if (!begin_drop(drop)) {
            return;
        }
    }

    run_pending_drops(depth);
}

bool Machine::begin_drop(const mir::DropIfAvailable& drop) {
    if (drop.place.projections.empty()) {
        const std::size_t index = states_base_ + drop.place.local.value;
        if (states_[index] != LocalState::Init) {
            return false;
        }
        states_[index] = LocalState::Moved;
    }

    if (!drop.run_glue) {
        return false;
    }

    const Loc value = place_loc(drop.place);
    if (!value.ok || !drops_.needs_drop(value.type)) {
        return false;
    }

    pending_drops_.push_back(
        PendingDrop{
            .depth = frames_.size(),
            .address = value.address,
            .type = value.type,
            .expand = false,
        }
    );
    return true;
}

void Machine::run_pending_drops(std::size_t depth) {
    while (!pending_drops_.empty() && pending_drops_.back().depth == depth && running()) {
        const PendingDrop item = pending_drops_.back();
        pending_drops_.pop_back();

        if (item.poison_after) {
            memory_.poison(item.address, layouts_.size_of(item.type));
            continue;
        }

        if (item.expand) {
            expand_drop(item);
            continue;
        }

        if (!drops_.needs_drop(item.type)) {
            continue;
        }

        if (options_.paranoid && !item.expand) {
            pending_drops_.push_back(
                PendingDrop{
                    .depth = item.depth,
                    .address = item.address,
                    .type = item.type,
                    .poison_after = true,
                }
            );
        }

        const sema::DefId method = drops_.user_drop(item.type);
        if (!method.valid()) {
            expand_drop(item);
            continue;
        }

        PendingDrop fields = item;
        fields.expand = true;
        pending_drops_.push_back(fields);
        call_user_drop(item, method);
        return;
    }
}

void Machine::expand_drop(const PendingDrop& item) {
    const std::size_t depth = item.depth;

    if (types_.kind(item.type) == sema::TypeKind::Array) {
        const RType element = types_.inner(item.type);
        const std::uint64_t length = types_.array_length(item.type);
        const std::uint32_t size = layouts_.size_of(element);

        for (std::uint64_t i = length; i > 0; --i) {
            pending_drops_.push_back(
                PendingDrop{
                    .depth = depth,
                    .address = item.address + ((i - 1) * size),
                    .type = element,
                    .expand = false,
                }
            );
        }
        return;
    }

    const Layout layout = layouts_.of(item.type);
    if (!layout.ok() || layout.is_union) {
        return;
    }

    std::uint32_t variant = 0;
    if (layout.is_enum) {
        variant = static_cast<std::uint32_t>(memory_.load_sized(item.address, layout.tag_size));
    }
    if (variant >= layout.variants) {
        return;
    }

    for (std::uint32_t i = layouts_.field_count(layout, variant); i > 0; --i) {
        const Field field = layouts_.field(layout, variant, i - 1);
        pending_drops_.push_back(
            PendingDrop{
                .depth = depth,
                .address = item.address + field.offset,
                .type = field.type,
                .expand = false,
            }
        );
    }
}

void Machine::call_user_drop(const PendingDrop& item, sema::DefId method) {
    const std::uint32_t body = program_.body_of(method);
    if (body == no_body) {
        return;
    }

    if (options_.paranoid) {
        ++user_drops_;
        if (memory_.is_dead(item.address, layouts_.size_of(item.type))) {
            fault("E-PARANOID-DOUBLE-DROP", "a value was dropped after it was already dropped");
            return;
        }
    }

    call_subst_ = drops_.drop_substitution(item.type, method);

    --frame().stmt;
    if (!push_frame(body, call_subst_, 0, mir::BlockId::none)) {
        return;
    }

    const Frame callee = frames_.back();
    const LocalSlot& slot = plans_.local(plans_.plan(callee.plan), 1);
    const sema::TypeKind receiver = types_.kind(slot.type);

    if (receiver == sema::TypeKind::Ref || receiver == sema::TypeKind::RefMut) {
        memory_.store<std::uint64_t>(callee.base + slot.offset, item.address);
    } else {
        memory_.copy(callee.base + slot.offset, item.address, layouts_.size_of(slot.type));
    }
    states_[callee.states + 1] = LocalState::Init;
    sync();
}

}
