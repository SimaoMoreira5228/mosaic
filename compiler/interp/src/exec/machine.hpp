#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "exec/plan.hpp"
#include "exec/runtime.hpp"
#include "ir/body.hpp"
#include "memory/memory.hpp"
#include "program/program.hpp"
#include "run.hpp"
#include "span.hpp"
#include "types/drop.hpp"
#include "types/layout.hpp"
#include "types/store.hpp"

namespace mosaic::interp {

enum class LocalState : std::uint8_t {
    Uninit,
    Init,
    Moved,
};

enum class Status : std::uint8_t {
    Running,
    Exited,
    Trapped,
    Faulted,
};

struct Loc {
    std::uint64_t address = 0;
    RType type;
    bool ok = false;
};

struct Frame {
    std::uint32_t body = 0;
    std::uint32_t plan = 0;
    std::uint32_t block = 0;
    std::uint32_t stmt = 0;
    std::uint32_t states = 0;
    std::uint64_t base = 0;
    std::uint64_t mark = 0;
    std::uint64_t dest = 0;
    std::uint32_t resume = mir::BlockId::none;
};

struct Context {
    const mir::Body* body = nullptr;
    std::uint32_t plan = 0;
    std::uint64_t base = 0;
    std::uint32_t states = 0;
    std::uint32_t index = 0;
};

struct PendingDrop {
    std::size_t depth = 0;
    std::uint64_t address = 0;
    RType type;
    bool expand = false;
    bool poison_after = false;
};

struct CallTarget {
    std::uint32_t body = no_body;
    std::uint64_t closure_env = 0;
    bool has_env = false;
    bool closure_owned_env = false;
    bool bitfield = false;
    sema::DefId def;
};

class Machine {
  public:
    Machine(
        const mir::Mir& mir,
        const mir::Env& env,
        const base::SourceMap& sources,
        const Options& options,
        const Streams& streams
    );

    explicit Machine(std::shared_ptr<Runtime> runtime);

    [[nodiscard]] Outcome run();

    [[nodiscard]] Outcome run_entry(std::uint32_t body);

    void
    dispatch_foreign_callback(std::uint64_t callback, std::uint8_t* out, const std::uint8_t* in);

    void run_worker(const ThreadTask& task);

    void wait_for_detached();

  private:
    [[nodiscard]] bool running() const {
        return status_ == Status::Running;
    }

    void step();
    void step_inner();
    void exec_statement(const mir::Statement& statement);
    void exec_terminator(const mir::Terminator& terminator);

    void exec_assign(const mir::Assign& assign);
    void poison_local(const mir::Place& place);
    void exec_drop(const mir::DropIfAvailable& drop);
    [[nodiscard]] bool begin_drop(const mir::DropIfAvailable& drop);
    void run_pending_drops(std::size_t depth);
    void expand_drop(const PendingDrop& item);
    void call_user_drop(const PendingDrop& item, sema::DefId method);
    void exec_goto(mir::BlockId target);
    void exec_branch(const mir::Branch& branch);
    void exec_switch(const mir::Switch& select);
    void exec_checked(const mir::Checked& checked);
    void exec_call(const mir::Call& call);
    void exec_foreign_call(const mir::Call& call, const ForeignCall& foreign);
    [[nodiscard]] const ForeignCall* find_foreign(sema::DefId def) const;
    void exec_bitfield(const mir::Call& call, const CallTarget& target);
    void exec_return();
    void exec_trap(mir::TrapKind kind);

    struct StackChunk {
        std::uint64_t base = 0;
        std::uint32_t size = 0;
        std::uint32_t used = 0;
    };

    [[nodiscard]] std::uint64_t stack_mark() const;
    [[nodiscard]] std::uint64_t allocate_stack(std::uint32_t size, std::uint32_t align);
    void release_stack(std::uint64_t mark);

    [[nodiscard]] bool push_frame(
        std::uint32_t body,
        std::span<const SubstEntry> subst,
        std::uint64_t dest,
        std::uint32_t resume
    );
    [[nodiscard]] bool resolve_direct(const mir::Call& call, CallTarget& target);
    [[nodiscard]] bool resolve_indirect(const mir::Call& call, CallTarget& target);
    [[nodiscard]] bool resolve_method(const mir::Call& call, CallTarget& target);
    void remap_method_subst(sema::DefId declared, sema::DefId found);
    void bind_extend_generics(sema::DefId method, RType receiver);
    [[nodiscard]] bool build_subst(mir::List<mir::TypeArg> args);
    [[nodiscard]] bool copy_arguments(const mir::Call& call, const CallTarget& target);
    [[nodiscard]] std::uint32_t intern_fn_ref(sema::DefId def, std::span<const SubstEntry> subst);
    void finish_main(const Frame& done);
    [[nodiscard]] bool is_error_variant(const Loc& value);

    [[nodiscard]] Loc local_loc(mir::LocalId local);
    [[nodiscard]] Loc place_loc(const mir::Place& place);
    [[nodiscard]] Loc project(Loc loc, const mir::Projection& projection, std::uint32_t& variant);
    [[nodiscard]] Loc operand_loc(const mir::Operand& operand, std::size_t slot);
    [[nodiscard]] Loc constant_loc(mir::ConstId id, std::size_t slot);
    [[nodiscard]] Loc item_loc(const mir::Constant& constant, RType type, std::size_t slot);
    [[nodiscard]] Loc const_value(std::uint32_t body, RType type);
    void mark_assigned(const mir::Place& place);

    void eval_rvalue(const mir::Rvalue& value, Loc dest);
    void eval_use(const mir::Use& use, Loc dest);
    void eval_raw_memory(const mir::RawMemory& memory, Loc dest);
    void eval_binary(const mir::Binary& binary, Loc dest);
    void eval_unary(const mir::Unary& unary, Loc dest);
    void eval_cast(const mir::Cast& cast, Loc dest);
    void eval_coerce(const Loc& source, Loc dest);
    void eval_aggregate(const mir::Aggregate& aggregate, Loc dest);
    void eval_borrow(const mir::Borrow& borrow, Loc dest);
    void eval_discriminant(const mir::Discriminant& discriminant, Loc dest);
    void eval_len(const mir::Len& len, Loc dest);
    void eval_subslice(const mir::Subslice& subslice, Loc dest);
    void eval_thread(const mir::Thread& thread, Loc dest);
    void eval_channel(const mir::Channel& channel, Loc dest);
    void run_drop_value(RType type, std::uint64_t address);
    void
    call_fn_ref(const FnRef& function, std::span<const std::uint64_t> args, std::uint64_t dest = 0);
    [[nodiscard]] FnRef resolve_fn_value(const Loc& value);
    void finish_thread_result(const std::shared_ptr<ThreadSlot>& slot);

    [[nodiscard]] bool
    eval_float_binary(mir::BinaryOp op, const Loc& lhs, const Loc& rhs, Loc dest);
    [[nodiscard]] bool
    eval_int_binary(mir::BinaryOp op, const Loc& lhs, const Loc& rhs, Loc dest, bool checked);
    [[nodiscard]] bool eval_compare(mir::BinaryOp op, const Loc& lhs, const Loc& rhs, Loc dest);
    [[nodiscard]] bool
    eval_operator(mir::BinaryOp op, const Loc& lhs, const Loc& rhs, Loc dest, std::uint32_t resume);
    [[nodiscard]] bool apply_checked(const mir::Checked& checked, Loc dest);
    [[nodiscard]] bool cast_number(mir::CastKind kind, const Loc& source, Loc dest);

    [[nodiscard]] bool equal(RType type, std::uint64_t lhs, std::uint64_t rhs);
    [[nodiscard]] int order(RType type, std::uint64_t lhs, std::uint64_t rhs);

    [[nodiscard]] std::uint64_t load_scalar(const Loc& loc);
    [[nodiscard]] std::uint64_t load_signed(const Loc& loc);
    [[nodiscard]] double load_float(const Loc& loc);
    void store_float(const Loc& loc, double value);
    void store_bool(const Loc& loc, bool value);
    void copy_value(Loc dest, const Loc& source);
    [[nodiscard]] bool is_sequence(sema::TypeKind kind) const;

    void exec_print(const mir::Call& call);
    void print_value(const Loc& loc);

    void raise(mir::TrapKind kind);
    void raise_named(std::string_view name, std::string message);
    void fault(std::string_view code, std::string message);
    void note_span(base::Span span);
    void trace_line(std::string_view what);
    [[nodiscard]] std::string location() const;

    void sync();

    [[nodiscard]] Context context() const {
        return Context{
            .body = body_,
            .plan = plan_id_,
            .base = base_,
            .states = states_base_,
            .index = body_index_,
        };
    }

    void restore(const Context& saved) {
        body_ = saved.body;
        plan_id_ = saved.plan;
        base_ = saved.base;
        states_base_ = saved.states;
        body_index_ = saved.index;
    }

    [[nodiscard]] Frame& frame() {
        return frames_.back();
    }

    [[nodiscard]] const Plan& plan() const {
        return plans_.plan(plan_id_);
    }

    std::shared_ptr<Runtime> runtime_;
    Memory& memory_;
    Program& program_;
    TypeStore& types_;
    Layouts& layouts_;
    DropShapes& drops_;
    Plans& plans_;
    Options options_;
    Streams streams_;
    std::vector<FnRef>& fn_refs_;
    std::vector<SubstEntry>& fn_substs_;
    std::vector<std::uint64_t>& const_values_;
    std::vector<std::uint8_t>& const_done_;
    sema::DefId& trap_handler_def_;
    std::vector<SubstEntry>& trap_handler_subst_;
    bool& in_trap_handler_;
    std::unique_lock<std::mutex> step_lock_;

    std::vector<StackChunk> stack_chunks_;
    std::uint32_t active_chunks_ = 0;
    std::vector<Frame> frames_;
    std::vector<LocalState> states_;
    std::vector<PendingDrop> pending_drops_;
    std::vector<SubstEntry> call_subst_;

    const mir::Body* body_ = nullptr;
    std::uint32_t plan_id_ = 0;
    std::uint64_t base_ = 0;
    std::uint32_t states_base_ = 0;
    std::uint32_t body_index_ = 0;
    std::uint64_t early_flag_ = 0;
    std::uint64_t early_slot_ = 0;

    Status status_ = Status::Running;
    int exit_code_ = 0;
    std::uint64_t steps_ = 0;
    std::uint64_t user_drops_ = 0;
    base::Span last_span_;
    std::uint32_t last_body_ = 0;
    std::string reason_;
    bool worker_ = false;
};

}
