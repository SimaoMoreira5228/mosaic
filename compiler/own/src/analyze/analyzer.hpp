#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "check.hpp"
#include "diagnostics.hpp"
#include "facts.hpp"
#include "interner.hpp"
#include "ir/body.hpp"
#include "ir/env.hpp"
#include "span.hpp"

namespace mosaic::own {

namespace code {

inline constexpr std::string_view move_use = "E-MOVE-USE";
inline constexpr std::string_view uninit_use = "E-UNINIT-USE";
inline constexpr std::string_view move_out = "E-MOVE-OUT-BORROW";
inline constexpr std::string_view move_partial = "E-MOVE-PARTIAL-DROP";
inline constexpr std::string_view borrow_conflict = "E-BORROW-CONFLICT";
inline constexpr std::string_view borrow_escape = "E-BORROW-ESCAPE";
inline constexpr std::string_view pending_move = "E-CLEANUP-PENDING-MOVE";
inline constexpr std::string_view cleanup_join = "E-CLEANUP-JOIN";
inline constexpr std::string_view leak = "E-OWN-LEAK";
inline constexpr std::string_view unconsumed = "E-OWN-UNCONSUMED";
inline constexpr std::string_view consume_join = "E-OWN-JOIN";
inline constexpr std::string_view internal = "E-OWN-INTERNAL";

}

enum class Access : std::uint8_t {
    Read,
    SharedBorrow,
    MutBorrow,
    Write,
    Move,
    Drop,
    ScopeEnd,
};

struct Loan {
    std::uint32_t statement = 0;
    std::uint32_t block = 0;
    bool exclusive = false;
    mir::Place place;
};

struct StoreEdge {
    std::uint32_t target = none;
    std::size_t offset = none;
};

struct Resolved {
    std::uint32_t path = none;
    bool indirect = false;
};

struct Reported {
    std::string_view code;
    base::Span span;
};

struct State {
    std::vector<std::uint8_t> paths;
    std::vector<std::uint8_t> obligations;
    std::vector<std::uint64_t> loans;
};

class Analyzer {
  public:
    Analyzer(
        const mir::Env& env,
        base::Diagnostics& diagnostics,
        const ViewStorageSummaries* summaries = nullptr
    );

    void set_report(OwnershipReport* report, std::uint32_t body_index);

    [[nodiscard]] bool run(const mir::Body& body);

    [[nodiscard]] const Facts& facts() const {
        return facts_;
    }

    [[nodiscard]] std::size_t error_count() const {
        return errors_;
    }

  private:
    void build_paths();
    void build_holders();
    void build_loans();
    void build_captures();
    [[nodiscard]] std::uint32_t
    find_child(std::uint32_t parent, mir::ProjectionKind kind, std::uint32_t value) const;
    [[nodiscard]] Resolved resolve(const mir::Place& place) const;
    [[nodiscard]] bool holds_refs(sema::TypeRef type, std::size_t depth) const;
    [[nodiscard]] bool declares_refs(sema::TypeRef type, std::size_t depth) const;
    [[nodiscard]] bool uses_parameters(sema::TypeRef type, std::size_t depth) const;
    [[nodiscard]] bool mentions_parameter(sema::TypeRef type, std::size_t depth) const;
    [[nodiscard]] bool has_drop(sema::TypeRef type) const;
    [[nodiscard]] bool prohibits_partial_move(sema::TypeRef type) const;
    void record_illegal_moves();
    [[nodiscard]] bool is_holder(mir::LocalId local) const {
        return facts_.holder_of[local.value] != none;
    }

    void compute_liveness();
    void prepare_liveness(std::uint32_t block);
    void live_through(const mir::Statement& statement, std::uint64_t* live) const;
    void live_through(const mir::Terminator& terminator, std::uint64_t* live) const;
    void use_local(mir::LocalId local, std::uint64_t* live) const;
    void use_place(const mir::Place& place, std::uint64_t* live) const;
    void kill_dest(const mir::Place& place, std::uint64_t* live) const;

    void solve();
    void init_entry();
    void load_entry(std::uint32_t block);
    void merge_into(std::uint32_t target);
    void run_block(std::uint32_t block);
    void report_pass();
    void check_joins();

    void transfer(const mir::Statement& statement, std::uint32_t statement_id);
    void transfer(const mir::Terminator& terminator);
    void transfer_assign(const mir::Assign& assign, std::uint32_t statement_id);
    void transfer_rvalue(const mir::Rvalue& value, std::uint32_t statement_id);
    void transfer_event(const mir::ObligationEvent& event);
    void transfer_drop(const mir::DropIfAvailable& drop, std::uint32_t statement_id);
    void transfer_storage_dead(const mir::StorageDead& dead);
    void reject_linear_move_captures(const mir::Aggregate& closure);
    void transfer_require(const mir::RequireConsumed& require);
    void transfer_mark(const mir::MarkConsumed& mark);
    [[nodiscard]] bool subtree_has_moved_descendant(std::uint32_t path) const;
    void
    report_unconsumed(const mir::RequireConsumed& require, std::uint32_t path, std::uint8_t states);
    void report_partial_consume(const mir::RequireConsumed& require, std::uint32_t path);
    [[nodiscard]] bool is_linear(sema::TypeRef type) const;
    void
    check_drop_complete(const Resolved& resolved, const mir::DropIfAvailable& drop, DropMode mode);
    [[nodiscard]] bool under_user_drop(std::uint32_t path, std::uint32_t root) const;
    void check_leaks();
    [[nodiscard]] bool certainly_drops(sema::TypeRef type, std::size_t depth) const;
    void transfer_call(const mir::Call& call);
    [[nodiscard]] bool is_store_target(const mir::Operand& operand) const;
    [[nodiscard]] sema::TypeRef place_type(const mir::Place& place) const;
    void collect_stores(const mir::Call& call);
    void collect_store_holders(const mir::Operand& target);
    void queue_store_edges(std::size_t first_edge, std::size_t offset);
    void discard_store_templates(std::size_t first_edge);
    [[nodiscard]] bool
    may_contain(sema::TypeRef holder, sema::TypeRef value, std::size_t depth) const;
    [[nodiscard]] bool
    adt_may_contain(sema::TypeRef holder, sema::TypeRef value, std::size_t depth) const;
    void apply_stores();
    [[nodiscard]] bool may_own_storage(sema::TypeRef type, std::size_t depth) const;
    [[nodiscard]] bool adt_may_own_storage(sema::TypeRef type, std::size_t depth) const;
    void release_non_owning_loans(const mir::Call& call, const mir::Place& dest);
    [[nodiscard]] bool callee_borrows_storage(const mir::Call& call) const;
    void check_stored_loans_outlive();
    void report_stored_escape(std::uint32_t loan, mir::LocalId target);
    void transfer_return();
    void use_operand(const mir::Operand& operand, bool gather = true);
    void borrow_place(const mir::Place& place, bool exclusive, std::uint32_t statement_id);
    void assign_dest(const mir::Place& dest, bool wide);
    void gather_loans(const mir::Place& place);
    void read_place(const mir::Place& place, Access access, bool deep);
    void move_place(const mir::Place& place, bool destructure);
    void write_place(const mir::Place& place, bool whole);
    void set_subtree(std::uint32_t path, std::uint8_t value);
    [[nodiscard]] std::uint8_t subtree_states(std::uint32_t path) const;
    [[nodiscard]] bool owns_storage(const mir::Place& place) const;
    [[nodiscard]] bool views_pointee(const mir::Place& place) const;

    void check_available(const Resolved& resolved, const mir::Place& place, bool deep);
    void check_parents(std::uint32_t path, const mir::Place& place);
    void check_partial_move(std::uint32_t path, const mir::Place& place);
    void check_conflict(const mir::Place& place, Access access, bool whole_assign);
    void check_activation(const mir::Call& call);
    void collect_live_loans();
    [[nodiscard]] std::uint32_t pinning_obligation(std::uint32_t loan) const;
    [[nodiscard]] bool overlaps(const Loan& loan, const mir::Place& place) const;

    void report_conflict(std::uint32_t loan, const mir::Place& place, Access access);
    void report_pinned_move(std::uint32_t obligation, const mir::Place& place);
    void report_escape(std::uint32_t loan);
    void error(std::string_view code, base::Span span, std::string message);
    void note(base::Span span, std::string message);
    [[nodiscard]] std::string describe(const mir::Place& place) const;
    [[nodiscard]] std::string describe_local(mir::LocalId local) const;
    [[nodiscard]] std::string field_label(
        sema::TypeRef owner,
        bool in_variant,
        std::uint32_t variant,
        std::uint32_t index
    ) const;
    [[nodiscard]] std::string describe_path(std::uint32_t path) const;

    void explain_moved(std::uint32_t path);
    void explain_loan(std::uint32_t loan);
    void build_predecessors();
    [[nodiscard]] std::optional<base::Span> find_move_origin(std::uint32_t path);
    [[nodiscard]] std::optional<base::Span> find_next_use(mir::LocalId local);
    [[nodiscard]] bool statement_moves(const mir::Statement& statement, std::uint32_t path) const;
    [[nodiscard]] bool
    terminator_moves(const mir::Terminator& terminator, std::uint32_t path) const;
    [[nodiscard]] bool statement_reinits(const mir::Statement& statement, std::uint32_t path) const;
    [[nodiscard]] bool statement_uses(const mir::Statement& statement, mir::LocalId local) const;
    [[nodiscard]] bool terminator_uses(const mir::Terminator& terminator, mir::LocalId local) const;
    [[nodiscard]] bool paths_overlap(std::uint32_t lhs, std::uint32_t rhs) const;

    void record_point(base::Span span);

    mir::Env env_;
    base::Diagnostics& diagnostics_;
    const ViewStorageSummaries* summaries_ = nullptr;
    std::optional<base::Symbol> drop_symbol_;
    OwnershipReport* ownership_report_ = nullptr;
    BodyOwnership* report_body_ = nullptr;

    const mir::Body* body_ = nullptr;
    base::FileId file_;
    Facts facts_;
    std::vector<Loan> loans_;
    std::vector<std::uint32_t> captured_by_;
    std::vector<std::uint8_t> weak_;
    std::vector<std::uint8_t> reserved_;
    std::vector<std::uint32_t> mentions_;
    std::vector<std::uint32_t> call_moves_;
    std::vector<StoreEdge> store_edges_;
    std::vector<StoreEdge> store_pending_;
    std::vector<std::uint64_t> store_pool_;
    std::vector<std::uint64_t> release_scratch_;
    std::vector<std::uint32_t> order_;
    std::vector<std::uint32_t> remap_;
    std::vector<PathNode> raw_;
    std::vector<std::uint8_t> flagged_moves_;

    State state_;
    std::vector<std::uint64_t> incoming_;
    std::vector<std::uint64_t> live_loans_;
    std::vector<std::uint64_t> live_weak_;
    std::vector<std::uint64_t> live_in_;
    std::vector<std::uint64_t> live_after_;
    std::vector<std::uint64_t> live_scratch_;
    std::vector<std::uint32_t> worklist_;
    std::vector<std::uint8_t> queued_;
    std::vector<std::uint32_t> pred_start_;
    std::vector<std::uint32_t> pred_list_;

    std::uint32_t holder_words_ = 0;
    std::uint32_t block_ = 0;
    std::uint32_t exclude_ = none;
    std::string_view current_code_;
    bool muted_ = false;
    std::vector<Reported> reported_;
    std::uint32_t index_ = 0;
    base::Span span_;
    bool report_ = false;
    bool live_ready_ = false;
    const std::uint64_t* after_ = nullptr;
    std::size_t errors_ = 0;
};

}
