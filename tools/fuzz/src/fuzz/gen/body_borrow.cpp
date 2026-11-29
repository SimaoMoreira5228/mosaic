#include <algorithm>

#include "fuzz/gen/body.hpp"

namespace mosaic::fuzz {

void BodyBuilder::emit_borrow_shared() {
    const auto index = pick({Kind::Token, Kind::Pair}, Access::Read);
    if (!index) {
        emit_create();
        return;
    }

    Var& source = vars_[*index];
    source.field_touched = source.field_touched || source.kind == Kind::Pair;
    const std::string place = source.kind == Kind::Pair ? source.name + ".a" : source.name;
    const std::string name = fresh_name();
    const int origin = static_cast<int>(*index);

    out_.line("let " + name + " = &" + place + ";");
    static_cast<void>(declare(name, Kind::SharedRef, rng_.between(1, 3), origin));
}

void BodyBuilder::emit_borrow_mut() {
    const auto index = pick({Kind::Token, Kind::Pair}, Access::Modify);
    if (!index) {
        emit_create();
        return;
    }

    Var& source = vars_[*index];
    source.field_touched = source.field_touched || source.kind == Kind::Pair;
    const std::string place = source.kind == Kind::Pair ? source.name + ".b" : source.name;
    const std::string name = fresh_name();
    const int origin = static_cast<int>(*index);

    out_.line("let " + name + " = &mut " + place + ";");
    static_cast<void>(declare(name, Kind::MutRef, rng_.between(1, 3), origin));
}

void BodyBuilder::emit_view() {
    const auto index = pick({Kind::Token}, Access::Read);
    if (!index) {
        emit_create();
        return;
    }

    const std::string name = fresh_name();
    const int origin = static_cast<int>(*index);

    out_.line("let " + name + " = peek(&" + vars_[*index].name + ");");
    static_cast<void>(declare(name, Kind::View, rng_.between(1, 3), origin));
}

void BodyBuilder::emit_use_borrow() {
    const bool relaxed = misuse();
    std::vector<std::size_t> candidates;

    for (std::size_t i = 0; i < vars_.size(); ++i) {
        const bool usable = is_borrow(vars_[i].kind) && (relaxed || vars_[i].uses_left > 0);
        if (usable) {
            candidates.push_back(i);
        }
    }

    if (candidates.empty()) {
        emit_create();
        return;
    }

    const std::size_t chosen = candidates[rng_.below(candidates.size())];
    Var& var = vars_[chosen];
    if (in_loop_ && chosen < loop_floor_) {
        var.loop_pinned = true;
    }
    if (var.uses_left == 0) {
        misuse_taken_ = true;
    }
    var.uses_left = std::max(var.uses_left - 1, 0);

    if (var.kind == Kind::View) {
        out_.line("print(6000 + " + var.name + ".token.tag);");
    } else if (var.kind == Kind::SharedRef && rng_.chance(30)) {
        out_.line("show(" + var.name + ");");
    } else if (var.kind == Kind::SharedRef) {
        out_.line("print(6000 + " + var.name + ".tag);");
    } else if (rng_.chance(25)) {
        out_.line("*" + var.name + " = make(" + std::to_string(fresh_id()) + ");");
    } else if (rng_.chance(30)) {
        out_.line("nudge(" + var.name + ");");
    } else {
        out_.line(var.name + ".tag += 1;");
    }
}

void BodyBuilder::emit_closure() {
    const int pick_kind = rng_.between(0, 3);

    if (pick_kind == 0) {
        const auto index = pick({Kind::Token}, Access::Read);
        if (index) {
            out_.line("print(6000 + apply(2) { it + " + vars_[*index].name + ".tag });");
            return;
        }
    }

    if (pick_kind == 1) {
        const auto index = pick({Kind::Token}, Access::Modify);
        if (index) {
            const std::string& name = vars_[*index].name;
            out_.line("print(6000 + apply(3) { " + name + ".tag += it; " + name + ".tag });");
            return;
        }
    }

    if (pick_kind == 2) {
        const auto index = pick({Kind::Lin}, Access::Move);
        if (index) {
            const std::string& name = vars_[*index].name;
            out_.line("print(6000 + consume_once(4) move { close(" + name + "); it });");
            vars_[*index].live = false;
            return;
        }
    }

    const auto index = pick({Kind::Token}, Access::Move);
    if (!index) {
        emit_create();
        return;
    }

    out_.line("apply(1) move { " + vars_[*index].name + ".tag + it };");
    vars_[*index].live = false;
}

}
