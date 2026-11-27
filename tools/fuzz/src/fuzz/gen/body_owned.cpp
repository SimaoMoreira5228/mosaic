#include <algorithm>

#include "fuzz/gen/body.hpp"

namespace mosaic::fuzz {

std::string BodyBuilder::construct(Kind kind) {
    if (kind == Kind::Pair) {
        const std::string first = std::to_string(fresh_id());
        const std::string second = std::to_string(fresh_id());
        return "Pair { a: make(" + first + "), b: make(" + second + ") }";
    }

    if (kind == Kind::Array) {
        const std::string first = std::to_string(fresh_id());
        const std::string second = std::to_string(fresh_id());
        return "[make(" + first + "), make(" + second + ")]";
    }

    if (kind == Kind::Maybe) {
        if (rng_.chance(25)) {
            return "None";
        }
        return "Some(make(" + std::to_string(fresh_id()) + "))";
    }

    if (kind == Kind::Lin) {
        return "open(" + std::to_string(fresh_id()) + ")";
    }

    return "make(" + std::to_string(fresh_id()) + ")";
}

void BodyBuilder::emit_create() {
    const std::vector<Kind> kinds = {Kind::Token, Kind::Pair, Kind::Maybe, Kind::Lin, Kind::Array};
    const Kind kind = kinds[rng_.weighted({5, 3, 2, 3, 2})];
    const std::string name = fresh_name();
    const std::string annotation = kind == Kind::Maybe ? ": Option<Token>" : "";

    out_.line("var " + name + annotation + " = " + construct(kind) + ";");
    static_cast<void>(declare(name, kind));
}

void BodyBuilder::emit_consume() {
    const auto index =
        pick({Kind::Token, Kind::Pair, Kind::Maybe, Kind::Lin, Kind::Array}, Access::Move);
    if (!index) {
        emit_create();
        return;
    }

    Var& var = vars_[*index];
    if (var.kind == Kind::Array) {
        out_.line("eat_array(" + var.name + ");");
    } else if (var.kind == Kind::Token) {
        out_.line("eat(" + var.name + ");");
    } else if (var.kind == Kind::Pair) {
        out_.line("eat_pair(" + var.name + ");");
    } else if (var.kind == Kind::Maybe) {
        out_.line("eat_maybe(" + var.name + ");");
    } else {
        out_.line("close(" + var.name + ");");
    }
    var.live = false;
}

void BodyBuilder::emit_move() {
    const auto index =
        pick({Kind::Token, Kind::Pair, Kind::Maybe, Kind::Lin, Kind::Array}, Access::Move);
    if (!index) {
        emit_create();
        return;
    }

    const Kind kind = vars_[*index].kind;
    const std::string source = vars_[*index].name;
    const std::string name = fresh_name();
    vars_[*index].live = false;

    out_.line("var " + name + " = " + source + ";");
    static_cast<void>(declare(name, kind));
}

void BodyBuilder::emit_reassign() {
    const bool include_linear = misuse();
    const auto index = include_linear
        ? pick({Kind::Token, Kind::Pair, Kind::Maybe, Kind::Lin, Kind::Array}, Access::Modify)
        : pick({Kind::Token, Kind::Pair, Kind::Maybe, Kind::Array}, Access::Modify);
    if (!index) {
        emit_create();
        return;
    }

    Var& var = vars_[*index];
    if (var.kind == Kind::Lin && var.live) {
        misuse_taken_ = true;
    }
    out_.line(var.name + " = " + construct(var.kind) + ";");
    if (var.path == path_) {
        var.live = true;
    }
}

void BodyBuilder::emit_destructure() {
    const auto index = pick({Kind::Pair}, Access::Move);
    if (!index) {
        emit_create();
        return;
    }

    const std::string source = vars_[*index].name;
    const std::string first = fresh_name();
    const std::string second = fresh_name();
    vars_[*index].live = false;

    out_.line("let Pair { a: " + first + ", b: " + second + " } = " + source + ";");
    vars_[declare(first, Kind::Token)].fixed = true;
    vars_[declare(second, Kind::Token)].fixed = true;
}

void BodyBuilder::emit_partial_move() {
    const auto index = pick({Kind::Pair}, Access::Move);
    if (!index) {
        emit_create();
        return;
    }

    const std::string name = fresh_name();
    out_.line("var " + name + " = " + vars_[*index].name + ".a;");
    vars_[*index].live = false;
    misuse_taken_ = true;
    static_cast<void>(declare(name, Kind::Token));
}

void BodyBuilder::emit_temporary() {
    const int variant = rng_.between(0, 5);
    const std::string id = std::to_string(fresh_id());

    if (variant == 0) {
        out_.line("make(" + id + ");");
    } else if (variant == 1) {
        out_.line("let _ = make(" + id + ");");
    } else if (variant == 2) {
        out_.line("eat(make(" + id + "));");
    } else if (variant == 3) {
        out_.line("let _ = " + construct(Kind::Pair) + ";");
    } else if (variant == 4) {
        out_.line("let _ = " + construct(Kind::Array) + ";");
    } else if (misuse()) {
        misuse_taken_ = true;
        out_.line(rng_.chance(50) ? "open(" + id + ");" : "let _ = open(" + id + ");");
    } else {
        out_.line("close(open(" + id + "));");
    }
}

void BodyBuilder::emit_array_access() {
    const auto index = pick({Kind::Array}, Access::Modify);
    if (!index) {
        emit_create();
        return;
    }

    Var& var = vars_[*index];
    var.field_touched = true;
    const int element = rng_.between(0, 1);
    const std::string place = var.name + "[" + std::to_string(element) + "]";
    const int variant = rng_.between(0, 3);

    if (variant == 0) {
        out_.line("print(6000 + " + place + ".tag);");
    } else if (variant == 1) {
        out_.line(place + ".tag += 1;");
    } else if (variant == 2) {
        out_.line("show(&" + place + ");");
    } else {
        const std::string name = fresh_name();
        misuse_taken_ = true;
        var.live = false;
        out_.line("var " + name + " = " + place + ";");
        static_cast<void>(declare(name, Kind::Token));
    }
}

void BodyBuilder::emit_read() {
    const auto index = pick({Kind::Token, Kind::Pair}, Access::Read);
    if (!index) {
        emit_create();
        return;
    }

    Var& var = vars_[*index];
    var.field_touched = var.field_touched || var.kind == Kind::Pair;
    const std::string field = var.kind == Kind::Pair ? ".a.tag" : ".tag";
    out_.line("print(6000 + " + var.name + field + ");");
}

void BodyBuilder::emit_mutate() {
    const auto index = pick({Kind::Token, Kind::Pair}, Access::Modify);
    if (!index) {
        emit_create();
        return;
    }

    Var& var = vars_[*index];
    var.field_touched = var.field_touched || var.kind == Kind::Pair;
    const std::string field = var.kind == Kind::Pair ? ".b.tag" : ".tag";
    out_.line(var.name + field + " += " + std::to_string(rng_.between(1, 4)) + ";");
}

void BodyBuilder::emit_call_borrow() {
    if (rng_.chance(50)) {
        const auto index = pick({Kind::Token, Kind::Pair}, Access::Read);
        if (index) {
            Var& var = vars_[*index];
            var.field_touched = var.field_touched || var.kind == Kind::Pair;
            const std::string place = var.kind == Kind::Pair ? var.name + ".a" : var.name;
            out_.line("show(&" + place + ");");
            return;
        }
    }

    const auto index = pick({Kind::Token, Kind::Pair}, Access::Modify);
    if (!index) {
        emit_create();
        return;
    }

    Var& var = vars_[*index];
    var.field_touched = var.field_touched || var.kind == Kind::Pair;
    const std::string place = var.kind == Kind::Pair ? var.name + ".b" : var.name;
    out_.line("nudge(&mut " + place + ");");
}

void BodyBuilder::emit_helper_call() {
    if (program_.functions.empty()) {
        emit_create();
        return;
    }

    const FunctionSignature& signature = program_.functions[rng_.below(program_.functions.size())];
    std::vector<std::string> arguments;
    std::vector<std::size_t> touched;
    int borrowed_origin = -1;

    for (const Kind kind : signature.params) {
        std::optional<std::size_t> index;
        if (kind == Kind::Token || kind == Kind::Pair) {
            if (rng_.chance(40)) {
                index = pick({kind}, Access::Move);
            }
        } else if (kind == Kind::SharedRef) {
            index = pick({Kind::Token}, Access::Read);
        } else {
            index = pick({Kind::Token}, Access::Modify);
        }

        const bool repeated = index && std::ranges::count(touched, *index) > 0;
        if (index && repeated && !misuse()) {
            index.reset();
        } else if (index && repeated) {
            misuse_taken_ = true;
        }

        if (!index && kind != Kind::Token && kind != Kind::Pair) {
            emit_create();
            return;
        }

        if (!index) {
            arguments.push_back(construct(kind));
            continue;
        }

        touched.push_back(*index);
        const std::string& name = vars_[*index].name;
        if (kind == Kind::SharedRef) {
            borrowed_origin = static_cast<int>(*index);
            arguments.push_back("&" + name);
        } else if (kind == Kind::MutRef) {
            arguments.push_back("&mut " + name);
        } else {
            arguments.push_back(name);
        }
    }

    if (signature.returns == ReturnKind::Result) {
        arguments.emplace_back(rng_.chance(50) ? "true" : "false");
    }

    std::string call = signature.name + "(";
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        call += i == 0 ? "" : ", ";
        call += arguments[i];
    }
    call += ")";

    for (std::size_t i = 0; i < signature.params.size(); ++i) {
        const bool by_value =
            signature.params[i] == Kind::Token || signature.params[i] == Kind::Pair;
        const bool from_variable = arguments[i].find('(') == std::string::npos;
        if (by_value && from_variable) {
            const auto found = std::ranges::find_if(vars_, [&](const Var& var) {
                return var.name == arguments[i];
            });
            found->live = false;
        }
    }

    if (signature.returns == ReturnKind::Token) {
        const std::string name = fresh_name();
        out_.line("var " + name + " = " + call + ";");
        static_cast<void>(declare(name, Kind::Token));
    } else if (signature.returns == ReturnKind::View) {
        const std::string name = fresh_name();
        out_.line("let " + name + " = " + call + ";");
        static_cast<void>(declare(name, Kind::View, rng_.between(1, 3), borrowed_origin));
    } else if (signature.returns == ReturnKind::Result) {
        out_.line("let _ = " + call + ";");
    } else {
        out_.line(call + ";");
    }
}

}
