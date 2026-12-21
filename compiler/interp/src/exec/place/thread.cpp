#include <cstdlib>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

#include "exec/machine.hpp"

namespace mosaic::interp {

void Machine::wait_for_detached() {
    if (runtime_->detached.empty()) {
        return;
    }
    std::unique_lock<std::mutex> lock(runtime_->mutex);
    runtime_->thread_done.wait(lock, [&] {
        for (const std::shared_ptr<ThreadSlot>& slot : runtime_->detached) {
            if (!slot->finished) {
                return false;
            }
        }
        return true;
    });
    runtime_->detached.clear();
}

void Machine::eval_thread(const mir::Thread& thread, Loc dest) {
    if (thread.op == mir::ThreadOp::Detach) {
        const Loc handle = operand_loc(thread.handle, 1);
        if (!handle.ok) {
            return;
        }
        const std::uint64_t id = load_scalar(handle);
        const auto found = runtime_->threads.find(id);
        if (found == runtime_->threads.end()) {
            fault("E-INTERP-THREAD", "attempt to detach an unknown thread handle");
            return;
        }
        const std::shared_ptr<ThreadSlot> slot = found->second;
        if (slot->thread.joinable()) {
            slot->thread.detach();
        }
        runtime_->threads.erase(found);
        runtime_->detached.push_back(slot);
        return;
    }
    if (thread.op == mir::ThreadOp::Join) {
        const RType result_type =
            types_.convert(body_->types, thread.result_type, plans_.subst_of(plan()));
        const Loc handle = operand_loc(thread.handle, 1);
        if (!handle.ok || !result_type.valid()) {
            return;
        }

        const std::uint64_t id = load_scalar(handle);
        const auto found = runtime_->threads.find(id);
        if (found == runtime_->threads.end()) {
            fault("E-INTERP-THREAD", "attempt to join an unknown thread handle");
            return;
        }

        const std::shared_ptr<ThreadSlot> slot = found->second;
        runtime_->thread_done.wait(step_lock_, [&] {
            return slot->finished;
        });
        if (slot->thread.joinable()) {
            slot->thread.join();
        }
        runtime_->threads.erase(found);

        const std::uint32_t size = layouts_.size_of(result_type);
        if (size != 0 && slot->result_addr != 0) {
            memory_.copy(dest.address, slot->result_addr, size);
            if (options_.paranoid) {
                memory_.poison(slot->result_addr, size);
            }
        }
        return;
    }

    const RType entry_type =
        types_.convert(body_->types, thread.entry_type, plans_.subst_of(plan()));
    const RType result_type =
        types_.convert(body_->types, thread.result_type, plans_.subst_of(plan()));
    const Loc entry = operand_loc(thread.entry, 1);
    if (!entry.ok || !entry_type.valid() || !result_type.valid()) {
        return;
    }

    const Layout entry_layout = layouts_.of(entry_type);
    const Layout result_layout = layouts_.of(result_type);
    if (!entry_layout.ok() || !result_layout.ok()) {
        fault("E-INTERP-TYPE", "thread entry has no concrete runtime layout");
        return;
    }

    const std::uint64_t env_addr = memory_.allocate_persistent(
        entry_layout.size == 0 ? 1 : entry_layout.size,
        entry_layout.align
    );
    if (env_addr == 0) {
        raise_named("stack_overflow", "the interpreter memory is exhausted");
        return;
    }
    if (entry_layout.size != 0) {
        memory_.copy(env_addr, entry.address, entry_layout.size);
    }

    ThreadTask task;
    task.result_type = result_type;
    task.env_addr = env_addr;
    const sema::TypeKind kind = types_.kind(entry_type);
    if (kind == sema::TypeKind::Closure) {
        const std::uint32_t closure = types_.node(entry_type).a;
        const std::uint32_t body = program_.body_of_closure(closure);
        if (body == no_body) {
            fault("E-INTERP-NO-BODY", "this closure has no lowered body");
            return;
        }
        const sema::ClosureInfo& info = program_.env().typed.closures.info(closure);
        task.body = body;
        task.subst = types_.closure_subst(entry_type);
        task.closure = true;
        task.consumes_env = info.consumes_captures();
    } else if (sema::is_fn_signature(kind)) {
        const std::uint64_t ref_id = memory_.load<std::uint64_t>(env_addr);
        if (ref_id == 0 || ref_id > fn_refs_.size()) {
            fault("E-INTERP-CALL", "the thread entry is not callable");
            return;
        }
        const FnRef ref = fn_refs_[ref_id - 1];
        task.body = program_.body_of(ref.def);
        task.subst.assign(
            fn_substs_.begin() + ref.first,
            fn_substs_.begin() + ref.first + ref.count
        );
        if (task.body == no_body) {
            fault("E-INTERP-NO-BODY", "the thread entry has no body to run");
            return;
        }
    } else {
        fault("E-INTERP-TYPE", "thread spawn needs a callable entry");
        return;
    }

    std::uint64_t result_addr = 0;
    if (result_layout.size != 0) {
        result_addr = memory_.allocate_persistent(result_layout.size, result_layout.align);
        if (result_addr == 0) {
            raise_named("stack_overflow", "the interpreter memory is exhausted");
            return;
        }
    }
    task.result_addr = result_addr;

    const std::shared_ptr<ThreadSlot> slot = std::make_shared<ThreadSlot>();
    slot->result_type = result_type;
    slot->result_addr = result_addr;

    try {
        slot->thread = std::thread([runtime = runtime_, slot, task = std::move(task)]() mutable {
            try {
                Machine worker(runtime);
                worker.run_worker(task);
            } catch (...) {
                std::_Exit(exit_fault);
            }
            {
                std::lock_guard<std::mutex> lock(runtime->mutex);
                slot->finished = true;
                runtime->thread_done.notify_all();
            }
        });
    } catch (...) {
        if (drops_.needs_drop(entry_type)) {
            run_drop_value(entry_type, env_addr);
        }
        memory_.store_sized(dest.address, layouts_.size_of(dest.type), 0);
        return;
    }

    const std::uint64_t id = runtime_->next_handle++;
    runtime_->threads.emplace(id, slot);
    memory_.store_sized(dest.address, layouts_.size_of(dest.type), id);
}

}
