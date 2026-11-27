#include "fuzz/gen/body.hpp"

#include <algorithm>

namespace mosaic::fuzz {

namespace {

constexpr int max_id = 990;

}

bool BodyBuilder::misuse() {
    if (settings_.misuse_percent == 0) {
        return false;
    }

    return rng_.chance(settings_.misuse_percent);
}

int BodyBuilder::fresh_id() {
    const int id = program_.next_id;
    program_.next_id = std::min(program_.next_id + 1, max_id);
    return id;
}

std::string BodyBuilder::fresh_name() {
    return "v" + std::to_string(program_.next_name++);
}

std::string BodyBuilder::condition() {
    const int left = rng_.between(0, 6);
    const int right = rng_.between(0, 6);
    return std::to_string(left) + " < " + std::to_string(right);
}

std::size_t BodyBuilder::shared_loans(std::size_t index) const {
    std::size_t count = 0;
    for (const Var& var : vars_) {
        const bool shared = var.kind == Kind::SharedRef || var.kind == Kind::View;
        if (shared && var.origin == static_cast<int>(index) &&
            (var.uses_left > 0 || var.loop_pinned)) {
            ++count;
        }
    }
    return count;
}

std::size_t BodyBuilder::exclusive_loans(std::size_t index) const {
    std::size_t count = 0;
    for (const Var& var : vars_) {
        if (var.kind == Kind::MutRef && var.origin == static_cast<int>(index) &&
            (var.uses_left > 0 || var.loop_pinned)) {
            ++count;
        }
    }
    return count;
}

bool BodyBuilder::can_read(std::size_t index) const {
    return vars_[index].live && exclusive_loans(index) == 0;
}

bool BodyBuilder::can_change(std::size_t index) const {
    return vars_[index].live && exclusive_loans(index) == 0 && shared_loans(index) == 0;
}

bool BodyBuilder::can_modify(std::size_t index) const {
    return can_change(index) && !vars_[index].fixed;
}

bool BodyBuilder::can_move(std::size_t index) const {
    const Var& var = vars_[index];
    if (!var.live || var.read_by_defer || !can_change(index)) {
        return false;
    }

    if (in_loop_ && index < loop_floor_) {
        return false;
    }

    if (var.field_touched && var.path != path_) {
        return false;
    }

    return var.kind != Kind::Lin || var.path == path_;
}

bool BodyBuilder::has_open_linear() const {
    return std::ranges::any_of(vars_, [](const Var& var) {
        return var.kind == Kind::Lin && var.live;
    });
}

bool BodyBuilder::has_uncovered_linear() const {
    return std::ranges::any_of(vars_, [](const Var& var) {
        return var.kind == Kind::Lin && var.live && !var.covered;
    });
}

bool BodyBuilder::has_discharged_errdefer() const {
    return std::ranges::any_of(vars_, [](const Var& var) {
        return var.kind == Kind::Lin && var.covered && !var.live;
    });
}

bool BodyBuilder::has_linear_since(std::size_t first_var) const {
    for (std::size_t i = first_var; i < vars_.size(); ++i) {
        if (vars_[i].kind == Kind::Lin && vars_[i].live) {
            return true;
        }
    }
    return false;
}

std::optional<std::size_t> BodyBuilder::pick(std::initializer_list<Kind> kinds, Access access) {
    const bool relaxed = misuse();
    std::vector<std::size_t> candidates;

    for (std::size_t i = 0; i < vars_.size(); ++i) {
        const bool kind_matches = std::ranges::find(kinds, vars_[i].kind) != kinds.end();
        if (!kind_matches) {
            continue;
        }

        bool allowed = true;
        if (relaxed && access == Access::Modify) {
            allowed = !vars_[i].fixed;
        } else if (!relaxed && access == Access::Read) {
            allowed = can_read(i);
        } else if (!relaxed && access == Access::Change) {
            allowed = can_change(i);
        } else if (!relaxed && access == Access::Modify) {
            allowed = can_modify(i);
        } else if (!relaxed) {
            allowed = can_move(i);
        }
        if (allowed) {
            candidates.push_back(i);
        }
    }

    if (candidates.empty()) {
        return std::nullopt;
    }

    const std::size_t chosen = candidates[rng_.below(candidates.size())];
    const bool legal = access == Access::Read ? can_read(chosen)
        : access == Access::Change            ? can_change(chosen)
        : access == Access::Modify            ? can_modify(chosen)
                                              : can_move(chosen);
    if (!legal) {
        misuse_taken_ = true;
    }
    return chosen;
}

std::size_t BodyBuilder::declare(const std::string& name, Kind kind, int uses, int origin) {
    Var var;
    var.name = name;
    var.kind = kind;
    var.path = path_;
    var.uses_left = uses;
    var.origin = origin;
    vars_.push_back(var);
    return vars_.size() - 1;
}

void BodyBuilder::add_parameter(const std::string& name, Kind kind) {
    const int uses = is_borrow(kind) ? 1000 : 0;
    vars_[declare(name, kind, uses, -1)].fixed = is_owned(kind);
}

void BodyBuilder::build_statements(int count) {
    for (int i = 0; i < count; ++i) {
        statement();
    }
}

void BodyBuilder::finish_scope(std::size_t first_var) {
    for (std::size_t i = vars_.size(); i > first_var; --i) {
        Var& var = vars_[i - 1];
        const bool owed = var.kind == Kind::Lin && var.live;
        if (owed && !misuse()) {
            out_.line("close(" + var.name + ");");
        } else if (owed) {
            misuse_taken_ = true;
        }
    }

    vars_.resize(first_var);
}

void BodyBuilder::emit_block(int count) {
    const std::size_t first_var = vars_.size();
    ++depth_;
    ++path_;
    build_statements(count);
    finish_scope(first_var);
    --path_;
    --depth_;
}

void BodyBuilder::statement() {
    struct Choice {
        int weight;
        void (BodyBuilder::*emit)();
    };

    const bool nest = depth_ < settings_.max_depth;
    const std::vector<Choice> choices = {
        {10, &BodyBuilder::emit_create},
        {8, &BodyBuilder::emit_consume},
        {4, &BodyBuilder::emit_move},
        {4, &BodyBuilder::emit_reassign},
        {3, &BodyBuilder::emit_destructure},
        {1, &BodyBuilder::emit_partial_move},
        {6, &BodyBuilder::emit_borrow_shared},
        {3, &BodyBuilder::emit_borrow_mut},
        {3, &BodyBuilder::emit_view},
        {8, &BodyBuilder::emit_use_borrow},
        {5, &BodyBuilder::emit_read},
        {3, &BodyBuilder::emit_mutate},
        {3, &BodyBuilder::emit_call_borrow},
        {6, &BodyBuilder::emit_helper_call},
        {nest ? 5 : 0, &BodyBuilder::emit_branch},
        {nest ? 2 : 0, &BodyBuilder::emit_linear_branch},
        {nest ? 4 : 0, &BodyBuilder::emit_loop},
        {nest ? 3 : 0, &BodyBuilder::emit_match},
        {3, &BodyBuilder::emit_defer},
        {fallible_ ? 3 : 0, &BodyBuilder::emit_errdefer},
        {fallible_ ? 4 : 0, &BodyBuilder::emit_try},
        {2, &BodyBuilder::emit_early_return},
        {in_loop_ ? 3 : 0, &BodyBuilder::emit_loop_exit},
        {4, &BodyBuilder::emit_closure},
        {4, &BodyBuilder::emit_temporary},
        {3, &BodyBuilder::emit_array_access},
    };

    std::vector<int> weights;
    for (const Choice& choice : choices) {
        weights.push_back(choice.weight);
    }

    const Choice& chosen = choices[rng_.weighted(weights)];
    (this->*chosen.emit)();
}

}
