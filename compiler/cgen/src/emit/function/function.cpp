#include <algorithm>
#include <type_traits>
#include <variant>

#include "emit/generator.hpp"
#include "ir/successors.hpp"

namespace mosaic::cgen {

namespace {

struct TrapText {
    std::string_view name;
    std::string_view message;
};

TrapText trap_text(mir::TrapKind kind) {
    switch (kind) {
    case mir::TrapKind::Overflow:
        return TrapText{.name = "overflow", .message = "arithmetic overflow"};
    case mir::TrapKind::BoundsCheck:
        return TrapText{.name = "bounds_check", .message = "index out of bounds"};
    case mir::TrapKind::SliceRange:
        return TrapText{.name = "slice_range", .message = "slice range out of bounds"};
    case mir::TrapKind::AssertFailed:
        return TrapText{.name = "assert_failed", .message = "assertion failed"};
    case mir::TrapKind::Unreachable:
        return TrapText{.name = "unreachable", .message = "entered unreachable code"};
    case mir::TrapKind::CastRange:
        return TrapText{.name = "cast_range", .message = "cast out of range for the target type"};
    }
    return TrapText{.name = "unknown", .message = "unknown trap"};
}

}

void Generator::emit_instance(std::uint32_t id) {
    const Instance inst = instances_[id];
    const mir::Body& body = mir_.bodies[inst.body];

    frame_.body = &body;
    frame_.body_index = inst.body;
    frame_.subst.assign(substs_.begin() + inst.first, substs_.begin() + inst.first + inst.count);

    frame_.locals.clear();
    for (const mir::LocalDecl& local : body.locals) {
        const RType type = convert(body, local.type, frame_.subst);
        if (!type.valid()) {
            const std::string_view name = env_.interner.resolve(body.name);
            fail("E-CGEN-TYPE", "a local of `" + std::string(name) + "` has no concrete type");
            return;
        }
        frame_.locals.push_back(type);
    }

    frame_.constants.clear();
    for (const mir::Constant& constant : body.constants) {
        frame_.constants.push_back(convert(body, constant.type, frame_.subst));
    }

    analyze(body);
    body_.clear();
    frame_.moved.clear();
    frame_.last = base::Span{};
    frame_.line_number = 0;

    for (std::uint32_t block = 0; block < body.blocks.size(); ++block) {
        emit_block(mir::BlockId{block});
    }

    const std::uint32_t range_start = static_cast<std::uint32_t>(functions_.view().size());

    const sema::FnSig* sig = body.def.valid() ? env_.typed.sigs.fn(body.def) : nullptr;
    if (sig != nullptr && sig->noinline) {
        functions_ << "MO_NOINLINE ";
    }
    if (sig != nullptr && sig->used) {
        functions_ << "MO_USED ";
    }

    write_signature(functions_, id, true);
    functions_ << " {\n";

    for (std::uint32_t local = 0; local < body.locals.size(); ++local) {
        const bool is_arg = local >= 1 && local <= body.arg_count;
        if (is_arg || (local != 0 && frame_.used[local] == 0)) {
            continue;
        }
        const sema::TypeKind kind = types_.kind(frame_.locals[local]);
        const bool unit = kind == sema::TypeKind::Void || kind == sema::TypeKind::Never;
        functions_ << "    " << ctypes_.name(frame_.locals[local]) << " l" << local
                   << (unit ? " = 0;\n" : ";\n");
    }

    for (std::uint32_t local = 0; local < body.locals.size(); ++local) {
        if (frame_.flagged[local] == 0) {
            continue;
        }

        const bool is_arg = local >= 1 && local <= body.arg_count;
        functions_ << "    uint8_t d" << local << " = " << (is_arg ? 1 : 0) << ";\n";
    }

    for (std::uint32_t local = 0; local < body.locals.size(); ++local) {
        const bool declared =
            local == 0 || frame_.used[local] != 0 || (local >= 1 && local <= body.arg_count);
        if (declared && frame_.read[local] == 0) {
            functions_ << "    (void)l" << local << ";\n";
        }
    }

    functions_ << body_.view() << "}\n\n";
    frame_.line_number = 0;

    if (!failed_) {
        module_ranges_.push_back(
            ModuleRange{
                .unit = body.unit,
                .start = range_start,
                .end = static_cast<std::uint32_t>(functions_.view().size()),
                .name = std::string(instance_name(id)),
            }
        );
    }
}

RType Generator::mir_type(const mir::Operand& operand) {
    if (operand.kind == mir::OperandKind::Constant) {
        return convert(*frame_.body, frame_.body->constant(operand.constant).type, frame_.subst);
    }

    RType type = frame_.locals[operand.place.local.value];
    for (const mir::Projection& projection : frame_.body->projections_of(operand.place)) {
        type = convert(*frame_.body, projection.type, frame_.subst);
    }
    return type;
}

bool Generator::traps_inline(const mir::Checked& checked) {
    if (!checked.trap.valid() || is_user_adt(mir_type(checked.lhs))) {
        return false;
    }

    const mir::Terminator& target = frame_.body->block(checked.trap).terminator;
    return std::holds_alternative<mir::Trap>(target.data) && target.span.empty();
}

bool Generator::is_user_adt(RType type) const {
    if (types_.kind(type) != sema::TypeKind::Adt) {
        return false;
    }

    const sema::DefId def{types_.node(type).a};
    return env_.package.defs[def].kind != sema::DefKind::Builtin;
}

void Generator::analyze(const mir::Body& body) {
    const std::size_t locals = body.locals.size();
    const std::size_t blocks = body.blocks.size();

    frame_.used.assign(locals, 0);
    frame_.read.assign(locals, 0);
    frame_.flagged.assign(locals, 0);
    frame_.reachable.assign(blocks, 0);
    frame_.targeted.assign(blocks, 0);
    frame_.entry_span.assign(blocks, base::Span{});
    frame_.stack.clear();

    frame_.used[0] = 1;
    frame_.reachable[0] = 1;
    frame_.stack.push_back(0);

    while (!frame_.stack.empty()) {
        const std::uint32_t current = frame_.stack.back();
        frame_.stack.pop_back();

        const mir::BasicBlock& block = body.blocks[current];
        base::Span last = frame_.entry_span[current];

        for (const mir::Statement& statement : body.statements_of(block)) {
            last = statement.span.empty() ? last : statement.span;
            touch_statement(statement);
        }

        last = block.terminator.span.empty() ? last : block.terminator.span;
        touch_terminator(block.terminator);

        const auto* checked = std::get_if<mir::Checked>(&block.terminator.data);
        const bool user_checked = checked != nullptr && checked->trap.valid() &&
            (is_user_adt(mir_type(checked->lhs)) || traps_inline(*checked));

        mir::for_each_successor(body, block.terminator, [&](mir::BlockId next) {
            if (user_checked && next == checked->trap) {
                return;
            }

            frame_.targeted[next.value] = 1;
            if (frame_.reachable[next.value] != 0) {
                return;
            }

            frame_.reachable[next.value] = 1;
            frame_.entry_span[next.value] = last;
            frame_.stack.push_back(next.value);
        });
    }

    for (std::uint32_t arg = 1; arg <= body.arg_count; ++arg) {
        frame_.used[arg] = 1;
    }
}

void Generator::touch_place(const mir::Place& place, bool read) {
    frame_.used[place.local.value] = 1;
    const std::span<const mir::Projection> projections = frame_.body->projections_of(place);

    if (read || !projections.empty()) {
        frame_.read[place.local.value] = 1;
    }

    for (const mir::Projection& projection : projections) {
        if (projection.kind == mir::ProjectionKind::Index) {
            frame_.used[projection.value] = 1;
            frame_.read[projection.value] = 1;
        }
    }
}

void Generator::touch_operand(const mir::Operand& operand) {
    if (operand.kind != mir::OperandKind::Constant) {
        touch_place(operand.place, true);
    }
}

void Generator::touch_statement(const mir::Statement& statement) {
    if (const auto* drop = std::get_if<mir::DropIfAvailable>(&statement.data)) {
        const mir::LocalId local = drop->place.local;
        const bool plain = drop->place.projections.empty();
        const bool glue = !plain || drops_.needs_drop(frame_.locals[local.value]);
        if (!glue) {
            return;
        }

        touch_place(drop->place, true);
        if (plain) {
            frame_.flagged[local.value] = 1;
        }
        return;
    }

    const auto* assign = std::get_if<mir::Assign>(&statement.data);
    if (assign == nullptr) {
        return;
    }

    touch_place(assign->dest, false);

    std::visit(
        [&](const auto& data) {
            using T = std::decay_t<decltype(data)>;

            if constexpr (
                std::is_same_v<T, mir::Use> || std::is_same_v<T, mir::Unary> ||
                std::is_same_v<T, mir::Cast> || std::is_same_v<T, mir::CStringRaw>
            ) {
                touch_operand(data.operand);
            } else if constexpr (std::is_same_v<T, mir::Binary>) {
                touch_operand(data.lhs);
                touch_operand(data.rhs);
            } else if constexpr (std::is_same_v<T, mir::Aggregate>) {
                for (const mir::Operand& operand : frame_.body->operands_of(data.operands)) {
                    touch_operand(operand);
                }
            } else if constexpr (std::is_same_v<T, mir::ArrayRepeat>) {
                touch_operand(data.value);
            } else if constexpr (
                std::is_same_v<T, mir::Borrow> || std::is_same_v<T, mir::Discriminant> ||
                std::is_same_v<T, mir::Len>
            ) {
                touch_place(data.place, true);
            } else if constexpr (std::is_same_v<T, mir::Subslice>) {
                touch_place(data.place, true);
                touch_operand(data.lower);
                touch_operand(data.upper);
            } else if constexpr (std::is_same_v<T, mir::ViewParts>) {
                touch_operand(data.pointer);
                touch_operand(data.length);
            } else if constexpr (std::is_same_v<T, mir::EarlyEnter>) {
                touch_operand(data.flag);
                touch_operand(data.slot);
                touch_place(data.previous_flag, false);
                touch_place(data.previous_slot, false);
            } else if constexpr (std::is_same_v<T, mir::EarlyLeave>) {
                touch_place(data.previous_flag, true);
                touch_place(data.previous_slot, true);
            } else if constexpr (std::is_same_v<T, mir::SetTrapHandler>) {
                touch_operand(data.handler);
            } else if constexpr (std::is_same_v<T, mir::RawMemory>) {
                touch_operand(data.pointer);
                if (data.op != mir::RawMemoryOp::Read) {
                    touch_operand(data.value);
                }
                if (data.op == mir::RawMemoryOp::Copy) {
                    touch_operand(data.count);
                }
            } else if constexpr (std::is_same_v<T, mir::Atomic>) {
                touch_operand(data.pointer);
                if (data.op == mir::AtomicOp::CompareExchange) {
                    touch_operand(data.expected);
                }
                if (data.op != mir::AtomicOp::Load) {
                    touch_operand(data.value);
                }
            } else if constexpr (std::is_same_v<T, mir::Thread>) {
                if (data.op == mir::ThreadOp::Spawn) {
                    touch_operand(data.entry);
                } else {
                    touch_operand(data.handle);
                }
            } else if constexpr (std::is_same_v<T, mir::Channel>) {
                switch (data.op) {
                case mir::ChannelOp::Create:
                    touch_operand(data.buffer);
                    touch_operand(data.capacity);
                    touch_operand(data.allocator);
                    touch_operand(data.release);
                    break;
                case mir::ChannelOp::Send:
                    touch_operand(data.handle);
                    touch_operand(data.value);
                    break;
                case mir::ChannelOp::Recv:
                case mir::ChannelOp::CloseSender:
                case mir::ChannelOp::CloseReceiver:
                case mir::ChannelOp::CloneSender:
                    touch_operand(data.handle);
                    break;
                }
            }
        },
        assign->value
    );
}

void Generator::touch_terminator(const mir::Terminator& terminator) {
    std::visit(
        [&](const auto& data) {
            using T = std::decay_t<decltype(data)>;

            if constexpr (std::is_same_v<T, mir::Branch>) {
                touch_operand(data.condition);
            } else if constexpr (std::is_same_v<T, mir::Switch>) {
                touch_operand(data.discriminant);
            } else if constexpr (std::is_same_v<T, mir::Return>) {
                const RType result =
                    convert(*frame_.body, frame_.body->locals[0].type, frame_.subst);
                const sema::TypeKind kind = types_.kind(result);
                if (kind != sema::TypeKind::Void && kind != sema::TypeKind::Never) {
                    frame_.read[0] = 1;
                }
            } else if constexpr (std::is_same_v<T, mir::Call>) {
                if (data.callee.kind == mir::CalleeKind::Indirect) {
                    touch_operand(data.callee.value);
                }
                for (const mir::Operand& operand : frame_.body->operands_of(data.args)) {
                    touch_operand(operand);
                }
                touch_place(data.dest, false);
            } else if constexpr (std::is_same_v<T, mir::Checked>) {
                touch_operand(data.lhs);
                touch_operand(data.rhs);
                touch_place(data.dest, false);
            }
        },
        terminator.data
    );
}

void Generator::emit_block(mir::BlockId id) {
    if (frame_.reachable[id.value] == 0) {
        return;
    }

    const mir::BasicBlock& block = frame_.body->block(id);
    frame_.last = frame_.entry_span[id.value];

    if (frame_.targeted[id.value] != 0) {
        body_ << "bb" << id.value << ":\n";
    }

    for (const mir::Statement& statement : frame_.body->statements_of(block)) {
        emit_statement(statement);
    }
    emit_terminator(block.terminator);
}

void Generator::emit_statement(const mir::Statement& statement) {
    if (std::holds_alternative<mir::StorageDead>(statement.data)) {
        return;
    }

    frame_.last = statement.span.empty() ? frame_.last : statement.span;
    frame_.moved.clear();
    write_line(body_, statement.span);

    if (const auto* assign = std::get_if<mir::Assign>(&statement.data)) {
        emit_assign(*assign);
        return;
    }

    if (const auto* drop = std::get_if<mir::DropIfAvailable>(&statement.data)) {
        emit_drop(*drop);
    }
}

void Generator::emit_terminator(const mir::Terminator& terminator) {
    frame_.last = terminator.span.empty() ? frame_.last : terminator.span;
    frame_.moved.clear();
    write_line(body_, terminator.span);

    const auto* checked = std::get_if<mir::Checked>(&terminator.data);
    const bool inline_trap = checked != nullptr && traps_inline(*checked);

    bool blind_successor = false;
    mir::for_each_successor(*frame_.body, terminator, [&](mir::BlockId next) {
        if (inline_trap && next == checked->trap) {
            return;
        }

        const mir::Terminator& target = frame_.body->block(next).terminator;
        const bool stops = std::holds_alternative<mir::Trap>(target.data) ||
            std::holds_alternative<mir::Unreachable>(target.data);
        blind_successor = blind_successor || (stops && target.span.empty());
    });
    if (blind_successor) {
        body_ << "    mo_last_loc = " << location(frame_.last) << ";\n";
    }

    blind_trap_ = std::holds_alternative<mir::Trap>(terminator.data) ||
        std::holds_alternative<mir::Unreachable>(terminator.data);
    blind_trap_ = blind_trap_ && terminator.span.empty();

    std::visit(
        [&](const auto& data) {
            using T = std::decay_t<decltype(data)>;

            if constexpr (std::is_same_v<T, mir::Goto>) {
                body_ << "    goto bb" << data.target.value << ";\n";
            } else if constexpr (std::is_same_v<T, mir::Branch>) {
                emit_branch(data);
            } else if constexpr (std::is_same_v<T, mir::Switch>) {
                emit_switch(data);
            } else if constexpr (std::is_same_v<T, mir::Return>) {
                const RType result =
                    convert(*frame_.body, frame_.body->locals[0].type, frame_.subst);
                const sema::TypeKind kind = types_.kind(result);
                if (kind == sema::TypeKind::Void || kind == sema::TypeKind::Never) {
                    body_ << "    return;\n";
                } else {
                    body_ << "    return l0;\n";
                }
            } else if constexpr (std::is_same_v<T, mir::Call>) {
                emit_call(data);
            } else if constexpr (std::is_same_v<T, mir::Checked>) {
                emit_checked(data);
            } else if constexpr (std::is_same_v<T, mir::Trap>) {
                emit_trap(data.kind);
            } else if constexpr (std::is_same_v<T, mir::Unreachable>) {
                emit_trap(mir::TrapKind::Unreachable);
            } else {
                line_fault("E-INTERP-UNTERMINATED", "control reached a block without a terminator");
            }
        },
        terminator.data
    );
}

void Generator::write_line(Buffer& out, base::Span span) {
    if (span.empty() || frame_.body == nullptr) {
        return;
    }

    const std::uint32_t unit = frame_.body->unit;
    if (unit >= env_.package.units.size()) {
        return;
    }

    const base::FileId id = env_.package.units[unit].file;
    if (id.value >= sources_.size()) {
        return;
    }

    const base::SourceFile& file = sources_.file(id);
    if (span.start > file.text().size()) {
        return;
    }

    const base::LineColumn where = file.line_column(span.start);
    if (where.line == 0 || (frame_.line_file == id && frame_.line_number == where.line)) {
        return;
    }

    frame_.line_file = id;
    frame_.line_number = where.line;

    out << "#line " << where.line << " \"";
    for (const char character : file.path()) {
        if (character == '\\' || character == '"') {
            out << '\\';
        }
        out << character;
    }
    out << "\"\n";
}

void Generator::emit_branch(const mir::Branch& branch) {
    const Val condition = operand_val(branch.condition, 0);
    if (!condition.ok) {
        return;
    }

    flush_moves();
    body_ << "    if (" << text(condition) << ") {\n        goto bb" << branch.then_block.value
          << ";\n    }\n    goto bb" << branch.else_block.value << ";\n";
}

void Generator::emit_switch(const mir::Switch& select) {
    const Val value = operand_val(select.discriminant, 0);
    if (!value.ok) {
        return;
    }

    flush_moves();

    const std::span<const mir::SwitchCase> cases = frame_.body->cases[select.cases];
    if (cases.empty()) {
        body_ << "    goto bb" << select.otherwise.value << ";\n";
        return;
    }

    body_ << "    {\n        uint64_t key = ";
    wide_cast(body_, value);
    body_ << ";\n        switch (key) {\n";

    for (std::size_t i = 0; i < cases.size(); ++i) {
        const auto same = [&](const mir::SwitchCase& arm) {
            return arm.value == cases[i].value;
        };
        if (std::ranges::any_of(cases.first(i), same)) {
            continue;
        }

        body_ << "        case UINT64_C(" << cases[i].value << "):\n            goto bb"
              << cases[i].target.value << ";\n";
    }

    body_ << "        default:\n            goto bb" << select.otherwise.value
          << ";\n        }\n    }\n";
}

void Generator::emit_trap(mir::TrapKind kind) {
    const TrapText text = trap_text(kind);
    body_ << "    mo_trap(";
    body_.quoted(text.name);
    body_ << ", ";
    body_.quoted(text.message);
    if (blind_trap_) {
        body_ << ", mo_last_loc);\n";
    } else {
        body_ << ", " << location(frame_.last) << ");\n";
    }
}

void Generator::line_fault(std::string_view code, std::string_view message) {
    body_ << "    mo_fault(";
    body_.quoted(code);
    body_ << ", ";
    body_.quoted(message);
    body_ << ", " << location(frame_.last) << ");\n";
}

}
