#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "facts.hpp"
#include "ir/body.hpp"
#include "ir/env.hpp"
#include "types/core/typed.hpp"
#include "validate/validate.hpp"

namespace mosaic::own {

enum class Use : std::uint8_t {
    Read,
    SharedBorrow,
    MutBorrow,
    Write,
    Move,
    Drop,
    ScopeEnd,
};

struct Touch {
    const mir::Place* place = nullptr;
    Use use = Use::Read;
    bool deep = true;
    bool operand = false;
    bool borrow = false;
    bool result_source = true;
    bool destructure = false;
};

struct LinearFrame {
    const sema::AdtInfo* info = nullptr;
    std::span<const sema::TypeRef> args;
};

struct StagedStore {
    std::uint32_t receiver = none;
    std::vector<std::uint64_t> loans;
};

class Validator {
  public:
    Validator(
        const mir::Body& body,
        const mir::Env& env,
        const Facts& facts,
        const ViewStorageSummaries* summaries = nullptr
    ) : body_(body), env_(env), typed_(env.typed), facts_(facts), summaries_(summaries) {
    }

    std::vector<ValidationError> run();

  private:
    void fail(std::string message);
    [[nodiscard]] bool well_formed();
    [[nodiscard]] bool holds(sema::TypeRef type, int depth) const;
    [[nodiscard]] bool uses_parameters(sema::TypeRef type, int depth) const;
    [[nodiscard]] bool mentions_parameter(sema::TypeRef type, int depth) const;
    [[nodiscard]] bool declared_payloads_hold(sema::TypeRef type, int depth) const;
    [[nodiscard]] std::uint32_t path_of(const mir::Place& place, bool& indirect);
    [[nodiscard]] std::uint8_t union_of(std::uint32_t path) const;
    [[nodiscard]] std::uint32_t holder(mir::LocalId local) const;

    void touches(const mir::Rvalue& value, std::vector<Touch>& out) const;
    void touches(const mir::Terminator& terminator, std::vector<Touch>& out) const;
    void live_before(const mir::Statement& statement, std::vector<std::uint64_t>& live);
    void live_before(const mir::Terminator& terminator, std::vector<std::uint64_t>& live);
    void mark_live(const mir::Place& place, std::vector<std::uint64_t>& live) const;
    void successors(const mir::Terminator& terminator);
    void kill(const mir::Place& place, std::vector<std::uint64_t>& live) const;
    void liveness();
    void block_liveness(std::uint32_t block);

    void check_entry();
    void replay(std::uint32_t block);
    void step(const mir::Statement& statement, std::uint32_t id);
    void step_terminator(const mir::Terminator& terminator);
    void apply(const Touch& touch, std::uint32_t statement_id);
    void write(const mir::Place& place, bool whole, bool wide);
    void drop(const mir::DropIfAvailable& dropped, std::uint32_t id);
    void
    check_glue_precondition(const mir::DropIfAvailable& dropped, std::uint32_t path, DropMode mode);
    [[nodiscard]] bool owns_glue(sema::TypeRef type, int depth) const;
    [[nodiscard]] bool declares_glue(sema::DefId def, int depth) const;
    [[nodiscard]] bool has_user_drop(sema::DefId def) const;
    void check_leaks();
    void require_consumed(const mir::RequireConsumed& required);
    void mark_consumed(const mir::MarkConsumed& marked);
    [[nodiscard]] bool owns_linear(sema::TypeRef type, int depth) const;
    [[nodiscard]] bool
    linear_in(sema::TypeRef type, std::vector<LinearFrame>& frames, int depth) const;
    [[nodiscard]] bool
    param_is_linear(sema::TypeRef type, std::vector<LinearFrame>& frames, int depth) const;
    [[nodiscard]] bool declared_linear(const sema::TypeNode& node) const;
    [[nodiscard]] bool
    closure_is_linear(std::uint32_t id, std::vector<LinearFrame>& frames, int depth) const;
    [[nodiscard]] bool
    adt_is_linear(sema::TypeRef type, std::vector<LinearFrame>& frames, int depth) const;
    [[nodiscard]] bool
    payloads_linear(const sema::AdtInfo& info, std::vector<LinearFrame>& frames, int depth) const;
    void check_return();
    void check_conflict(const mir::Place& place, Use use, bool whole);
    void check_edge(std::uint32_t target);
    [[nodiscard]] bool conflicts(
        const mir::Place& borrowed,
        bool exclusive,
        const mir::Place& place,
        Use use,
        bool whole
    ) const;
    [[nodiscard]] bool owns(const mir::Place& place) const;
    [[nodiscard]] bool views(const mir::Place& place) const;
    [[nodiscard]] bool loan_of(std::uint32_t id, const mir::Place*& place, bool& exclusive) const;
    void find_weak();
    void check_activation(const mir::Call& call);
    [[nodiscard]] sema::TypeRef place_type(const mir::Place& place) const;
    [[nodiscard]] bool stores_through(const mir::Operand& operand) const;
    [[nodiscard]] bool can_hold(sema::TypeRef container, sema::TypeRef value, int depth) const;
    [[nodiscard]] bool adt_can_hold(sema::TypeRef container, sema::TypeRef value, int depth) const;
    void stage_stores(const mir::Call& call);
    void commit_stores();
    [[nodiscard]] bool can_own_storage(sema::TypeRef type, int depth) const;
    [[nodiscard]] bool adt_can_own_storage(sema::TypeRef type, int depth) const;
    void release_non_owning_loans(const mir::Call& call, const mir::Place& dest);
    [[nodiscard]] bool callee_borrows_storage(const mir::Call& call) const;
    void check_stored_loans_outlive();

    const mir::Body& body_;
    const mir::Env& env_;
    const sema::Typed& typed_;
    const Facts& facts_;
    const ViewStorageSummaries* summaries_ = nullptr;
    std::vector<ValidationError> errors_;
    std::size_t paths_ = 0;
    std::size_t obligations_ = 0;
    std::size_t holders_ = 0;
    std::size_t words_ = 0;
    std::size_t holder_words_ = 0;

    std::vector<std::uint8_t> path_state_;
    std::vector<std::uint8_t> obligation_state_;
    std::vector<std::uint64_t> loan_state_;
    std::vector<std::uint64_t> incoming_;
    std::vector<std::uint64_t> conflict_loans_;
    std::vector<std::uint64_t> live_in_;
    std::vector<std::uint64_t> live_after_;
    std::vector<std::uint64_t> live_scratch_;
    std::vector<StagedStore> staged_stores_;
    std::vector<Touch> touched_;
    std::vector<Touch> live_touched_;
    std::vector<std::uint8_t> weak_;
    std::vector<std::uint8_t> captured_;
    std::vector<std::uint8_t> reserved_;
    std::vector<std::uint32_t> succ_;
    const std::uint64_t* after_ = nullptr;
    std::uint32_t block_ = 0;
    std::uint32_t index_ = 0;
    std::uint32_t exclude_ = none;
};

}
