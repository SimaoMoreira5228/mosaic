#pragma once

#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

#include "fuzz/gen/emitter.hpp"
#include "fuzz/gen/rng.hpp"
#include "fuzz/gen/state.hpp"

namespace mosaic::fuzz {

struct BodySettings {
    int misuse_percent = 0;
    int budget = 20;
    ReturnKind returns = ReturnKind::Unit;
    std::size_t max_depth = 3;
};

class BodyBuilder {
  public:
    BodyBuilder(Rng& rng, Emitter& out, ProgramState& program, const BodySettings& settings) :
        rng_(rng), out_(out), program_(program), settings_(settings),
        fallible_(settings.returns == ReturnKind::Result) {
    }

    void add_parameter(const std::string& name, Kind kind);

    void build_statements(int count);

    void finish_scope(std::size_t first_var);

    [[nodiscard]] std::string return_statement();

    [[nodiscard]] std::size_t var_count() const {
        return vars_.size();
    }

    [[nodiscard]] bool misuse_taken() const {
        return misuse_taken_;
    }

  private:
    enum class Access : std::uint8_t {
        Read,
        Change,
        Modify,
        Move,
    };

    [[nodiscard]] bool misuse();
    [[nodiscard]] int fresh_id();
    [[nodiscard]] std::string fresh_name();
    [[nodiscard]] std::string condition();

    [[nodiscard]] std::size_t shared_loans(std::size_t index) const;
    [[nodiscard]] std::size_t exclusive_loans(std::size_t index) const;
    [[nodiscard]] bool can_read(std::size_t index) const;
    [[nodiscard]] bool can_change(std::size_t index) const;
    [[nodiscard]] bool can_modify(std::size_t index) const;
    [[nodiscard]] bool can_move(std::size_t index) const;
    [[nodiscard]] std::string construct(Kind kind);
    [[nodiscard]] bool has_open_linear() const;
    [[nodiscard]] bool has_uncovered_linear() const;
    [[nodiscard]] bool has_discharged_errdefer() const;
    [[nodiscard]] bool has_linear_since(std::size_t first_var) const;

    [[nodiscard]] std::optional<std::size_t> pick(std::initializer_list<Kind> kinds, Access access);

    std::size_t declare(const std::string& name, Kind kind, int uses = 0, int origin = -1);

    void statement();
    void emit_create();
    void emit_consume();
    void emit_move();
    void emit_reassign();
    void emit_destructure();
    void emit_partial_move();
    void emit_borrow_shared();
    void emit_borrow_mut();
    void emit_view();
    void emit_use_borrow();
    void emit_read();
    void emit_mutate();
    void emit_call_borrow();
    void emit_helper_call();
    void emit_branch();
    void emit_linear_branch();
    void emit_loop();
    void emit_match();
    void emit_defer();
    void emit_errdefer();
    void emit_try();
    void emit_early_return();
    void emit_loop_exit();
    void emit_closure();
    void emit_temporary();
    void emit_array_access();
    void emit_block(int count);

    Rng& rng_;
    Emitter& out_;
    ProgramState& program_;
    BodySettings settings_;
    std::vector<Var> vars_;
    int path_ = 0;
    std::size_t depth_ = 0;
    std::size_t loop_floor_ = 0;
    bool in_loop_ = false;
    bool misuse_taken_ = false;
    bool fallible_ = false;
};

}
