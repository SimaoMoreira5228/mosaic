#include "fuzz/gen/pool_function.hpp"

#include <algorithm>

namespace mosaic::fuzz {

namespace {

constexpr int slot_count = 4;

struct HandleVar {
    std::string name;
    bool valid = true;
};

struct PoolView {
    std::string name;
    int uses_left = 0;
    bool exclusive = false;
};

class PoolScript {
  public:
    PoolScript(Rng& rng, Emitter& out, ProgramState& program, int misuse_percent) :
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
        return std::ranges::any_of(views_, [&](const PoolView& view) {
            return view.uses_left > 0 && (view.exclusive || !exclusive_only);
        });
    }

    bool allow(bool exclusive_only) {
        if (!loans_live(exclusive_only)) {
            return true;
        }

        if (relaxed()) {
            misused_ = true;
            return true;
        }
        return false;
    }

    std::string fresh_name() {
        return "h" + std::to_string(program_.next_name++);
    }

    int fresh_id() {
        const int id = program_.next_id;
        program_.next_id = std::min(program_.next_id + 1, 990);
        return id;
    }

    HandleVar* pick_handle(bool want_valid) {
        std::vector<HandleVar*> candidates;
        for (HandleVar& handle : handles_) {
            if (handle.valid == want_valid) {
                candidates.push_back(&handle);
            }
        }

        if (candidates.empty()) {
            return nullptr;
        }
        return candidates[rng_.below(candidates.size())];
    }

    void step() {
        const std::size_t choice = rng_.weighted({5, 3, 3, 3, 2, 3, 2});
        if (choice == 0) {
            insert();
        } else if (choice == 1) {
            remove();
        } else if (choice == 2) {
            look_up();
        } else if (choice == 3) {
            open_view(false);
        } else if (choice == 4) {
            open_view(true);
        } else if (choice == 5) {
            use_view();
        } else {
            clear();
        }
    }

    void insert() {
        const int live =
            static_cast<int>(std::ranges::count_if(handles_, [](const HandleVar& handle) {
                return handle.valid;
            }));
        if (live >= slot_count || !allow(false)) {
            return;
        }

        HandleVar handle;
        handle.name = fresh_name();
        out_.line(
            "let " + handle.name + " = pool.insert(make(" + std::to_string(fresh_id()) +
            ")).unwrap();"
        );
        handles_.push_back(handle);
    }

    void remove() {
        HandleVar* handle = pick_handle(true);
        if (handle == nullptr || !allow(false)) {
            return;
        }

        out_.line("let _ = pool.remove(" + handle->name + ");");
        handle->valid = false;
    }

    void look_up() {
        HandleVar* handle = pick_handle(rng_.chance(70));
        if (handle == nullptr || !allow(true)) {
            return;
        }

        const std::string bound = fresh_name();
        out_.open("match pool.get(" + handle->name + ") {");
        out_.line("Some(" + bound + ") => print(6000 + " + bound + ".tag),");
        out_.line("None => print(9001),");
        out_.close();
    }

    void open_view(bool exclusive) {
        HandleVar* handle = pick_handle(true);
        if (handle == nullptr || !allow(!exclusive)) {
            return;
        }

        PoolView view;
        view.name = fresh_name();
        view.uses_left = rng_.between(1, 3);
        view.exclusive = exclusive;
        const std::string getter = exclusive ? "get_mut" : "get";
        out_.line("let " + view.name + " = pool." + getter + "(" + handle->name + ").unwrap();");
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

        PoolView& view = views_[candidates[rng_.below(candidates.size())]];
        --view.uses_left;
        out_.line(
            view.exclusive ? view.name + ".tag += 1;" : "print(6000 + " + view.name + ".tag);"
        );
    }

    void clear() {
        if (!allow(false)) {
            return;
        }

        out_.line("pool.clear();");
        for (HandleVar& handle : handles_) {
            handle.valid = false;
        }
    }

    Rng& rng_;
    Emitter& out_;
    ProgramState& program_;
    int misuse_percent_;
    bool misused_ = false;
    std::vector<HandleVar> handles_;
    std::vector<PoolView> views_;
};

}

std::vector<std::string> pool_imports() {
    return {
        "import std.alloc.pool;",
        "import std.core.option;",
        "import std.core.result;",
    };
}

bool emit_pool_function(
    Rng& rng,
    Emitter& out,
    ProgramState& program,
    const std::string& name,
    int misuse_percent
) {
    out.open("fn " + name + "() {");
    out.line("var slots: Option<Token>[4] = [None, None, None, None];");
    out.line("var generations: u32[4] = [0, 0, 0, 0];");
    out.line("let slot_storage = &mut slots;");
    out.line("let generation_storage = &mut generations;");
    out.line("var pool = pool.new(slot_storage[:], generation_storage[:]);");

    PoolScript script(rng, out, program, misuse_percent);
    script.run(rng.between(3, 14));

    out.close();
    out.blank();
    return script.misused();
}

}
