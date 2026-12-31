#include "exec/machine.hpp"

#include <cstdlib>
#include <memory>
#include <type_traits>
#include <utility>
#include <variant>

namespace mosaic::interp {

Machine::Machine(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources,
    const Options& options,
    const Streams& streams
) : Machine(std::make_shared<Runtime>(mir, env, sources, options, streams)) {
}

Machine::Machine(std::shared_ptr<Runtime> runtime) :
    runtime_(std::move(runtime)), memory_(runtime_->memory), program_(runtime_->program),
    types_(runtime_->types), layouts_(runtime_->layouts), drops_(runtime_->drops),
    plans_(runtime_->plans), options_(runtime_->options), streams_(runtime_->streams),
    fn_refs_(runtime_->fn_refs), fn_substs_(runtime_->fn_substs),
    const_values_(runtime_->const_values), const_done_(runtime_->const_done),
    trap_handler_def_(runtime_->trap_handler_def),
    trap_handler_subst_(runtime_->trap_handler_subst), in_trap_handler_(runtime_->in_trap_handler),
    step_lock_(runtime_->mutex, std::defer_lock) {
    if (options_.bind_foreign != nullptr) {
        options_.bind_foreign(
            options_.foreign_context,
            this,
            [](void* host, std::uint64_t callback, std::uint8_t* out, const std::uint8_t* in) {
                static_cast<Machine*>(host)->dispatch_foreign_callback(callback, out, in);
            }
        );
    }
}

Outcome Machine::run() {
    const std::optional<std::uint32_t> main = program_.find_main();
    if (!main) {
        fault("E-INTERP-NO-MAIN", "the package has no `main` function to run");
        return Outcome{
            .halt = Halt::Faulted,
            .exit_code = exit_code_,
            .steps = steps_,
            .user_drops = user_drops_
        };
    }

    return run_entry(*main);
}

Outcome Machine::run_entry(std::uint32_t body) {
    if (program_.body(body).arg_count != 0) {
        fault("E-INTERP-MAIN-SIGNATURE", "an entry point must not take parameters");
        return Outcome{
            .halt = Halt::Faulted,
            .exit_code = exit_code_,
            .steps = steps_,
            .user_drops = user_drops_
        };
    }

    const bool owner = !step_lock_.owns_lock();
    if (owner) {
        step_lock_.lock();
    }
    if (push_frame(body, {}, 0, mir::BlockId::none)) {
        sync();
    }
    if (owner) {
        step_lock_.unlock();
    }

    while (running()) {
        step();
    }
    wait_for_detached();

    Halt halt = Halt::Exited;
    if (status_ == Status::Trapped) {
        halt = Halt::Trapped;
    } else if (status_ == Status::Faulted) {
        halt = Halt::Faulted;
    }
    return Outcome{
        .halt = halt,
        .exit_code = exit_code_,
        .steps = steps_,
        .user_drops = user_drops_
    };
}

std::uint64_t Machine::stack_mark() const {
    if (active_chunks_ == 0) {
        return 0;
    }
    const StackChunk& chunk = stack_chunks_[active_chunks_ - 1];
    return (static_cast<std::uint64_t>(active_chunks_ - 1) << 32U) |
        static_cast<std::uint64_t>(chunk.used);
}

std::uint64_t Machine::allocate_stack(std::uint32_t size, std::uint32_t align) {
    constexpr std::uint32_t chunk_size = 64U * 1024U;
    if (size == 0) {
        size = 1;
    }
    if (align == 0) {
        align = 1;
    }

    if (active_chunks_ != 0) {
        StackChunk& chunk = stack_chunks_[active_chunks_ - 1];
        const std::uint64_t aligned = (chunk.base + chunk.used + align - 1) / align * align;
        const std::uint64_t end = aligned + size;
        if (end <= chunk.base + chunk.size) {
            chunk.used = static_cast<std::uint32_t>(end - chunk.base);
            if (options_.paranoid) {
                memory_.unpoison(aligned, size);
            }
            return aligned;
        }
    }

    std::uint32_t next = active_chunks_;
    if (next >= stack_chunks_.size()) {
        const std::uint32_t wanted = size + align > chunk_size ? size + align : chunk_size;
        const std::uint64_t base = memory_.allocate_persistent(wanted, frame_align);
        if (base == 0) {
            return 0;
        }
        stack_chunks_.push_back(StackChunk{.base = base, .size = wanted, .used = 0});
    } else {
        stack_chunks_[next].used = 0;
    }

    active_chunks_ = next + 1;
    StackChunk& chunk = stack_chunks_[next];
    const std::uint64_t aligned = (chunk.base + align - 1) / align * align;
    const std::uint64_t end = aligned + size;
    if (end > chunk.base + chunk.size) {
        return 0;
    }
    chunk.used = static_cast<std::uint32_t>(end - chunk.base);
    if (options_.paranoid) {
        memory_.unpoison(aligned, size);
    }
    return aligned;
}

void Machine::release_stack(std::uint64_t mark) {
    if (stack_chunks_.empty()) {
        return;
    }
    const std::uint32_t index = static_cast<std::uint32_t>(mark >> 32U);
    const std::uint32_t offset = static_cast<std::uint32_t>(mark & 0xffffffffU);
    if (index >= stack_chunks_.size() || offset > stack_chunks_[index].size) {
        return;
    }

    for (std::uint32_t i = active_chunks_; i > index + 1; --i) {
        StackChunk& chunk = stack_chunks_[i - 1];
        if (options_.paranoid && chunk.used != 0) {
            memory_.poison(chunk.base, chunk.used);
        }
        chunk.used = 0;
    }
    StackChunk& chunk = stack_chunks_[index];
    if (options_.paranoid && chunk.used > offset) {
        memory_.poison(chunk.base + offset, chunk.used - offset);
    }
    chunk.used = offset;
    active_chunks_ = index + 1;
}

void Machine::run_worker(const ThreadTask& task) {
    worker_ = true;
    const bool owner = !step_lock_.owns_lock();
    if (owner) {
        step_lock_.lock();
    }
    bool started = false;
    if (task.body == no_body) {
        fault("E-INTERP-NO-BODY", "a thread entry has no lowered body");
    } else if (push_frame(task.body, task.subst, task.result_addr, mir::BlockId::none)) {
        const Frame callee = frames_.back();
        const Plan& callee_plan = plans_.plan(callee.plan);
        if (task.closure) {
            const LocalSlot& slot = plans_.local(callee_plan, 1);
            if (task.consumes_env) {
                memory_.copy(callee.base + slot.offset, task.env_addr, layouts_.size_of(slot.type));
            } else {
                memory_.store<std::uint64_t>(callee.base + slot.offset, task.env_addr);
            }
            states_[callee.states + 1] = LocalState::Init;
        }
        started = true;
        sync();
    }
    if (owner) {
        step_lock_.unlock();
    }

    if (started) {
        while (running() && !frames_.empty()) {
            step();
        }
    }

    if (status_ == Status::Trapped || status_ == Status::Faulted) {
        streams_.out.flush();
        streams_.err.flush();
        const int code = exit_code_ != 0 ? exit_code_
            : status_ == Status::Trapped ? exit_trap
                                         : exit_fault;
        std::_Exit(code);
    }
}

void Machine::sync() {
    const Frame& current = frames_.back();
    body_index_ = current.body;
    body_ = &program_.body(current.body);
    plan_id_ = current.plan;
    base_ = current.base;
    states_base_ = current.states;
}

void Machine::step() {
    const bool owner = !step_lock_.owns_lock();
    if (owner) {
        step_lock_.lock();
    }
    step_inner();
    if (owner) {
        step_lock_.unlock();
    }
}

void Machine::step_inner() {
    if (options_.step_limit != 0 && steps_ >= options_.step_limit) {
        fault("E-INTERP-STEP-LIMIT", "the program exceeded the step limit");
        return;
    }
    ++steps_;

    const std::size_t index = frames_.size() - 1;
    const mir::BasicBlock& block = body_->block(mir::BlockId{frames_[index].block});
    const std::span<const mir::Statement> statements = body_->statements_of(block);

    if (frames_[index].stmt < statements.size()) {
        exec_statement(statements[frames_[index].stmt]);
        ++frames_[index].stmt;
    } else {
        exec_terminator(block.terminator);
    }

    if (memory_.dead_read()) {
        fault(
            "E-PARANOID-DEAD-READ",
            "the program read memory that was freed, dropped or out of scope"
        );
    }

    if (memory_.faulted()) {
        fault("E-INTERP-MEMORY", "the program touched memory outside its allocations");
    }
}

void Machine::poison_local(const mir::Place& place) {
    const Loc value = place_loc(place);
    if (!value.ok) {
        return;
    }

    memory_.poison(value.address, layouts_.size_of(value.type));
}

void Machine::exec_statement(const mir::Statement& statement) {
    if (const auto* dead = std::get_if<mir::StorageDead>(&statement.data)) {
        if (options_.paranoid) {
            poison_local(dead->place);
        }
        return;
    }

    note_span(statement.span);

    if (const auto* assign = std::get_if<mir::Assign>(&statement.data)) {
        trace_line("assign");
        exec_assign(*assign);
        return;
    }

    if (const auto* drop = std::get_if<mir::DropIfAvailable>(&statement.data)) {
        trace_line("drop");
        exec_drop(*drop);
        return;
    }

    trace_line("obligation");
}

void Machine::exec_terminator(const mir::Terminator& terminator) {
    note_span(terminator.span);

    std::visit(
        [&](const auto& data) {
            using T = std::decay_t<decltype(data)>;

            if constexpr (std::is_same_v<T, mir::Goto>) {
                trace_line("goto");
                exec_goto(data.target);
            } else if constexpr (std::is_same_v<T, mir::Branch>) {
                trace_line("branch");
                exec_branch(data);
            } else if constexpr (std::is_same_v<T, mir::Switch>) {
                trace_line("switch");
                exec_switch(data);
            } else if constexpr (std::is_same_v<T, mir::Return>) {
                trace_line("return");
                exec_return();
            } else if constexpr (std::is_same_v<T, mir::Call>) {
                trace_line("call");
                exec_call(data);
            } else if constexpr (std::is_same_v<T, mir::Checked>) {
                trace_line("checked");
                exec_checked(data);
            } else if constexpr (std::is_same_v<T, mir::Trap>) {
                trace_line("trap");
                exec_trap(data.kind);
            } else if constexpr (std::is_same_v<T, mir::Unreachable>) {
                trace_line("unreachable");
                raise(mir::TrapKind::Unreachable);
            } else {
                fault("E-INTERP-UNTERMINATED", "control reached a block without a terminator");
            }
        },
        terminator.data
    );
}

void Machine::exec_goto(mir::BlockId target) {
    if (!target.valid()) {
        fault("E-INTERP-CONTROL", "control flow reached a missing block");
        return;
    }

    Frame& current = frame();
    current.block = target.value;
    current.stmt = 0;
}

void Machine::exec_branch(const mir::Branch& branch) {
    const Loc condition = operand_loc(branch.condition, 0);
    if (!condition.ok) {
        return;
    }

    const bool taken = load_scalar(condition) != 0;
    exec_goto(taken ? branch.then_block : branch.else_block);
}

void Machine::exec_switch(const mir::Switch& select) {
    const Loc value = operand_loc(select.discriminant, 0);
    if (!value.ok) {
        return;
    }

    const std::uint64_t key = load_signed(value);
    for (const mir::SwitchCase& arm : body_->cases[select.cases]) {
        if (arm.value == key) {
            exec_goto(arm.target);
            return;
        }
    }
    exec_goto(select.otherwise);
}

void Machine::exec_trap(mir::TrapKind kind) {
    raise(kind);
}

void Machine::exec_checked(const mir::Checked& checked) {
    const Loc dest = place_loc(checked.dest);
    if (!dest.ok) {
        return;
    }

    const std::size_t frames = frames_.size();
    const std::uint32_t caller_states = states_base_;
    if (apply_checked(checked, dest)) {
        states_base_ = caller_states;
        mark_assigned(checked.dest);
        states_base_ = frames_.back().states;
        if (frames_.size() == frames) {
            exec_goto(checked.target);
        }
        return;
    }

    if (running()) {
        exec_goto(checked.trap);
    }
}

void Machine::exec_assign(const mir::Assign& assign) {
    const Loc dest = place_loc(assign.dest);
    if (!dest.ok) {
        return;
    }

    const std::uint32_t caller_states = states_base_;
    eval_rvalue(assign.value, dest);
    if (running()) {
        states_base_ = caller_states;
        mark_assigned(assign.dest);
        states_base_ = frames_.back().states;
    }
}

Outcome run_main(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources,
    const Options& options,
    const Streams& streams
) {
    Machine machine(mir, env, sources, options, streams);
    return machine.run();
}

Outcome run_body(
    const mir::Mir& mir,
    const mir::Env& env,
    const base::SourceMap& sources,
    std::uint32_t body,
    const Options& options,
    const Streams& streams
) {
    Machine machine(mir, env, sources, options, streams);
    return machine.run_entry(body);
}

}
