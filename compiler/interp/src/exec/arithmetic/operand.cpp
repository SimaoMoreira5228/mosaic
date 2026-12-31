#include <algorithm>
#include <bit>

#include "exec/machine.hpp"

namespace mosaic::interp {

Loc Machine::operand_loc(const mir::Operand& operand, std::size_t slot) {
    if (operand.kind == mir::OperandKind::Constant) {
        return constant_loc(operand.constant, slot);
    }

    const Loc loc = place_loc(operand.place);
    if (!loc.ok) {
        return loc;
    }

    if (mir::is_move_operand(operand.kind) && operand.place.projections.empty()) {
        states_[states_base_ + operand.place.local.value] = LocalState::Moved;
    }
    return loc;
}

Loc Machine::constant_loc(mir::ConstId id, std::size_t slot) {
    const mir::Constant& constant = body_->constant(id);
    const RType type = plans_.constant_type(plan(), id.value);
    if (!type.valid()) {
        fault("E-INTERP-TYPE", "a constant has no concrete runtime type");
        return Loc{};
    }

    const std::uint64_t address = Memory::scratch(slot);
    const Loc loc{.address = address, .type = type, .ok = true};
    const std::uint32_t size = layouts_.size_of(type);

    switch (constant.kind) {
    case mir::ConstKind::Unit:
        break;
    case mir::ConstKind::Bool:
        memory_.store<std::uint8_t>(address, constant.bits != 0 ? 1 : 0);
        break;
    case mir::ConstKind::Int:
        memory_.store_sized(address, size, constant.bits);
        break;
    case mir::ConstKind::Float:
        store_float(loc, std::bit_cast<double>(constant.bits));
        break;
    case mir::ConstKind::Char:
        memory_.store<std::uint32_t>(address, static_cast<std::uint32_t>(constant.bits));
        break;
    case mir::ConstKind::Str:
        memory_.store<std::uint64_t>(address, program_.string_address(body_index_, id));
        if (size > 8) {
            memory_.store<std::uint64_t>(address + 8, constant.text.count);
        }
        break;
    case mir::ConstKind::Null:
        memory_.store<std::uint64_t>(address, 0);
        break;
    case mir::ConstKind::Item:
        return item_loc(constant, type, slot);
    }
    return loc;
}

Loc Machine::item_loc(const mir::Constant& constant, RType type, std::size_t slot) {
    const sema::Def& def = program_.env().package.defs[constant.def];

    if (def.kind == sema::DefKind::Const) {
        return const_value(program_.body_of(constant.def), type);
    }

    if (!build_subst(constant.type_args)) {
        return Loc{};
    }

    const std::uint64_t address = Memory::scratch(slot);
    memory_.store<std::uint64_t>(address, intern_fn_ref(constant.def, call_subst_));
    return Loc{.address = address, .type = type, .ok = true};
}

Loc Machine::const_value(std::uint32_t body, RType type) {
    if (body == no_body || const_values_[body] == 0) {
        fault("E-INTERP-CONST", "a constant item has no evaluable body");
        return Loc{};
    }

    const Loc result{.address = const_values_[body], .type = type, .ok = true};
    if (const_done_[body] != 0) {
        return result;
    }

    const Context saved = context();
    const std::size_t depth = frames_.size();
    if (!push_frame(body, {}, const_values_[body], mir::BlockId::none)) {
        return Loc{};
    }

    sync();
    while (running() && frames_.size() > depth) {
        step();
    }

    if (!running()) {
        return Loc{};
    }

    restore(saved);
    const_done_[body] = 1;
    return result;
}

bool Machine::build_subst(mir::List<mir::TypeArg> args) {
    call_subst_.clear();

    for (const mir::TypeArg& arg : body_->type_args[args]) {
        const sema::TypeNode node = body_->types.node(arg.param);
        if (node.kind != sema::TypeKind::Param && node.kind != sema::TypeKind::ConstParam) {
            continue;
        }

        const RType type = types_.convert(body_->types, arg.type, plans_.subst_of(plan()));
        if (!type.valid()) {
            fault("E-INTERP-TYPE", "a generic argument has no concrete runtime type");
            return false;
        }
        call_subst_.push_back(SubstEntry{.unit = node.b, .index = node.a, .type = type});
    }

    std::ranges::sort(call_subst_);
    return true;
}

std::uint32_t Machine::intern_fn_ref(sema::DefId def, std::span<const SubstEntry> subst) {
    for (std::size_t i = 0; i < fn_refs_.size(); ++i) {
        const FnRef& known = fn_refs_[i];
        const std::span<const SubstEntry> entries =
            std::span<const SubstEntry>(fn_substs_).subspan(known.first, known.count);

        if (known.def == def && std::ranges::equal(entries, subst)) {
            return static_cast<std::uint32_t>(i + 1);
        }
    }

    fn_refs_.push_back(
        FnRef{
            .def = def,
            .first = static_cast<std::uint32_t>(fn_substs_.size()),
            .count = static_cast<std::uint32_t>(subst.size()),
        }
    );
    fn_substs_.insert(fn_substs_.end(), subst.begin(), subst.end());
    return static_cast<std::uint32_t>(fn_refs_.size());
}

}
