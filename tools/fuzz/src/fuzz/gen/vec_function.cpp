#include "fuzz/gen/vec_function.hpp"

#include <algorithm>

namespace mosaic::fuzz {

namespace {

constexpr int max_elements = 6;

struct ElementView {
    std::string name;
    int uses_left = 0;
    bool exclusive = false;
};

class VecScript {
  public:
    VecScript(Rng& rng, Emitter& out, ProgramState& program, int misuse_percent) :
        rng_(rng), out_(out), program_(program), misuse_percent_(misuse_percent) {
    }

    void run(int steps) {
        for (int i = 0; i < steps; ++i) {
            step();
        }
    }

    [[nodiscard]] bool misused() const {
        return misused_;
    }

  private:
    bool relaxed() {
        return misuse_percent_ != 0 && rng_.chance(misuse_percent_);
    }

    bool loans_live(bool exclusive_only) const {
        return std::ranges::any_of(views_, [&](const ElementView& view) {
            return view.uses_left > 0 && (view.exclusive || !exclusive_only);
        });
    }

    std::string fresh_name() {
        return "e" + std::to_string(program_.next_name++);
    }

    int fresh_id() {
        const int id = program_.next_id;
        program_.next_id = std::min(program_.next_id + 1, 990);
        return id;
    }

    bool may_change() {
        if (!loans_live(false)) {
            return true;
        }

        if (relaxed()) {
            misused_ = true;
            return true;
        }
        return false;
    }

    bool may_read() {
        if (!loans_live(true)) {
            return true;
        }

        if (relaxed()) {
            misused_ = true;
            return true;
        }
        return false;
    }

    void step() {
        const std::size_t choice = rng_.weighted({6, 3, 3, 2, 2, 4, 3, 3, 2});
        if (choice == 0) {
            push();
        } else if (choice == 1) {
            pop();
        } else if (choice == 2) {
            remove();
        } else if (choice == 3) {
            truncate();
        } else if (choice == 4) {
            clear();
        } else if (choice == 5) {
            open_view(false);
        } else if (choice == 6) {
            use_view();
        } else if (choice == 7) {
            each();
        } else {
            open_view(true);
        }
    }

    void push() {
        if (length_ >= max_elements || !may_change()) {
            return;
        }

        out_.line("items.try_push(make(" + std::to_string(fresh_id()) + ")).unwrap();");
        ++length_;
    }

    void pop() {
        if (length_ == 0 || !may_change()) {
            return;
        }

        const std::string name = fresh_name();
        out_.line("let " + name + " = items.pop();");
        --length_;
        if (rng_.chance(50)) {
            const std::string bound = fresh_name();
            out_.open("match " + name + " {");
            out_.line("Some(" + bound + ") => eat(" + bound + "),");
            out_.line("None => print(9001),");
            out_.close();
        }
    }

    void remove() {
        if (length_ == 0 || !may_change()) {
            return;
        }

        const int index = rng_.between(0, length_ - 1);
        out_.line("let _ = items.remove(" + std::to_string(index) + ");");
        --length_;
    }

    void truncate() {
        if (length_ == 0 || !may_change()) {
            return;
        }

        const int keep = rng_.between(0, length_);
        out_.line("items.truncate(" + std::to_string(keep) + ");");
        length_ = keep;
    }

    void clear() {
        if (!may_change()) {
            return;
        }

        out_.line("items.clear();");
        length_ = 0;
    }

    void open_view(bool exclusive) {
        if (length_ == 0) {
            return;
        }

        const bool allowed = exclusive ? may_change() : may_read();
        if (!allowed) {
            return;
        }

        ElementView view;
        view.name = fresh_name();
        view.uses_left = rng_.between(1, 3);
        view.exclusive = exclusive;

        const int index = rng_.between(0, length_ - 1);
        const std::string getter = exclusive ? "get_mut" : "get";
        out_.line(
            "let " + view.name + " = items." + getter + "(" + std::to_string(index) + ").unwrap();"
        );
        views_.push_back(view);
    }

    void use_view() {
        std::vector<std::size_t> candidates;
        for (std::size_t i = 0; i < views_.size(); ++i) {
            if (views_[i].uses_left > 0) {
                candidates.push_back(i);
            }
        }

        if (candidates.empty()) {
            return;
        }

        ElementView& view = views_[candidates[rng_.below(candidates.size())]];
        --view.uses_left;
        out_.line(
            view.exclusive ? view.name + ".tag += 1;" : "print(6000 + " + view.name + ".tag);"
        );
    }

    void each() {
        if (!may_read()) {
            return;
        }

        out_.open("items.each() {");
        out_.line("print(6000 + it.tag);");
        out_.close("};");
    }

    Rng& rng_;
    Emitter& out_;
    ProgramState& program_;
    int misuse_percent_;
    int length_ = 0;
    bool misused_ = false;
    std::vector<ElementView> views_;
};

}

std::vector<std::string> vec_imports() {
    return {
        "import std.alloc.bump;",
        "import std.alloc.tracking;",
        "import std.alloc.vec;",
        "import std.core.option;",
        "import std.core.result;",
        "import std.testing;",
    };
}

bool emit_vec_function(
    Rng& rng,
    Emitter& out,
    ProgramState& program,
    const std::string& name,
    int misuse_percent
) {
    out.open("fn " + name + "() {");
    out.open("var storage = [");
    for (int i = 0; i < 4; ++i) {
        out.line("testing.ZERO_KILOBYTE,");
    }
    out.close("];");
    out.line(
        "var tracker = tracking.Tracking.wrap(bump.new(&raw mut storage[0][0] as raw<u8>, 4096));"
    );
    out.open("{");
    out.line("let allocator = tracking.share(&tracker);");
    out.line("var items: vec.Vec<Token, tracking.Shared> = vec.Vec.new_in(allocator);");

    VecScript script(rng, out, program, misuse_percent);
    script.run(rng.between(3, 14));

    out.close();
    out.line("testing.expect_eq(tracker.live_blocks(), 0);");
    out.close();
    out.blank();
    return script.misused();
}

}
