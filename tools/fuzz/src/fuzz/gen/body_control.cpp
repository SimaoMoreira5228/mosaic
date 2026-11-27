#include <algorithm>

#include "fuzz/gen/body.hpp"

namespace mosaic::fuzz {

void BodyBuilder::emit_branch() {
    out_.open("if " + condition() + " {");
    emit_block(rng_.between(1, 4));

    if (rng_.chance(50)) {
        out_.reopen("} else {");
        emit_block(rng_.between(1, 3));
    }
    out_.close();
}

void BodyBuilder::emit_linear_branch() {
    const auto index = pick({Kind::Lin}, Access::Move);
    if (!index) {
        emit_create();
        return;
    }

    const std::string name = vars_[*index].name;
    vars_[*index].live = false;

    out_.open("if " + condition() + " {");
    out_.line("close(" + name + ");");
    if (!misuse()) {
        out_.reopen("} else {");
        out_.line("close(" + name + ");");
    } else {
        misuse_taken_ = true;
    }
    out_.close();
}

void BodyBuilder::emit_loop() {
    const std::string counter = fresh_name();
    out_.line("var " + counter + " = 0;");
    out_.open("while " + counter + " < " + std::to_string(rng_.between(1, 3)) + " {");
    out_.line(counter + " += 1;");

    const bool was_in_loop = in_loop_;
    const std::size_t was_floor = loop_floor_;
    in_loop_ = true;
    loop_floor_ = vars_.size();

    emit_block(rng_.between(1, 5));

    if (!was_in_loop) {
        for (Var& var : vars_) {
            var.loop_pinned = false;
        }
    }
    in_loop_ = was_in_loop;
    loop_floor_ = was_floor;
    out_.close();
}

void BodyBuilder::emit_match() {
    const auto index = pick({Kind::Maybe}, Access::Move);
    if (!index) {
        emit_create();
        return;
    }

    const std::string source = vars_[*index].name;
    const std::string bound = fresh_name();
    vars_[*index].live = false;

    const bool if_let = rng_.chance(40);
    if (if_let) {
        out_.open("if let Some(" + bound + ") = " + source + " {");
    } else {
        out_.open("match " + source + " {");
        out_.open("Some(" + bound + ") => {");
    }

    const std::size_t first_var = vars_.size();
    ++path_;
    ++depth_;
    vars_[declare(bound, Kind::Token)].fixed = true;
    if (rng_.chance(50)) {
        out_.line("eat(" + bound + ");");
        vars_[first_var].live = false;
    }
    build_statements(rng_.between(0, 2));
    finish_scope(first_var);
    --depth_;
    --path_;

    if (if_let) {
        out_.close();
        return;
    }

    out_.close();
    out_.open("None => {");
    emit_block(rng_.between(0, 2));
    out_.line("print(9001);");
    out_.close();
    out_.close();
}

void BodyBuilder::emit_defer() {
    const int variant = rng_.between(0, 2);

    if (variant == 0) {
        const auto index = pick({Kind::Lin}, Access::Move);
        if (index) {
            out_.open("defer {");
            out_.line("close(" + vars_[*index].name + ");");
            out_.close();
            vars_[*index].live = false;
            return;
        }
    }

    if (variant == 1) {
        const auto index = pick({Kind::Token}, Access::Read);
        if (index) {
            out_.open("defer {");
            out_.line("show(&" + vars_[*index].name + ");");
            out_.close();
            vars_[*index].read_by_defer = true;
            return;
        }
    }

    out_.open("defer {");
    out_.line("print(" + std::to_string(7000 + rng_.between(0, 99)) + ");");
    out_.close();
}

void BodyBuilder::emit_errdefer() {
    const auto index = pick({Kind::Lin}, Access::Move);
    if (!index || vars_[*index].covered) {
        emit_create();
        return;
    }

    out_.open("errdefer {");
    out_.line("close(" + vars_[*index].name + ");");
    out_.close();
    vars_[*index].covered = true;
}

void BodyBuilder::emit_try() {
    const bool broken = has_uncovered_linear() || has_discharged_errdefer();
    if (broken && !misuse()) {
        emit_create();
        return;
    }

    if (broken) {
        misuse_taken_ = true;
    }

    const std::string argument = rng_.chance(60) ? "ok" : "true";
    out_.line("try step(" + argument + ");");
}

void BodyBuilder::emit_early_return() {
    const bool unit = settings_.returns == ReturnKind::Unit;
    const bool result = settings_.returns == ReturnKind::Result;
    if (!unit && !result) {
        emit_create();
        return;
    }

    if (has_open_linear()) {
        if (!misuse()) {
            emit_create();
            return;
        }
        misuse_taken_ = true;
    }

    out_.open("if " + condition() + " {");
    out_.line(result ? "return Ok();" : "return;");
    out_.close();
}

void BodyBuilder::emit_loop_exit() {
    if (has_linear_since(loop_floor_)) {
        if (!misuse()) {
            emit_create();
            return;
        }
        misuse_taken_ = true;
    }

    out_.open("if " + condition() + " {");
    out_.line(rng_.chance(50) ? "break;" : "continue;");
    out_.close();
}

std::string BodyBuilder::return_statement() {
    if (settings_.returns == ReturnKind::Result) {
        return "return Ok();";
    }

    if (settings_.returns == ReturnKind::Token) {
        const auto index = pick({Kind::Token}, Access::Move);
        if (index) {
            const std::string name = vars_[*index].name;
            vars_[*index].live = false;
            return "return " + name + ";";
        }
        return "return make(" + std::to_string(fresh_id()) + ");";
    }

    if (settings_.returns == ReturnKind::View && misuse()) {
        misuse_taken_ = true;
        const std::string local = fresh_name();
        out_.line("var " + local + " = make(" + std::to_string(fresh_id()) + ");");
        return "return peek(&" + local + ");";
    }

    if (settings_.returns == ReturnKind::View) {
        return "return peek(" + vars_.front().name + ");";
    }

    return "";
}

}
