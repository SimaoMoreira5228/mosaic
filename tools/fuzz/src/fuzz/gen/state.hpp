#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace mosaic::fuzz {

enum class Kind : std::uint8_t {
    Token,
    Pair,
    Maybe,
    Lin,
    Array,
    SharedRef,
    MutRef,
    View,
};

enum class ReturnKind : std::uint8_t {
    Unit,
    Token,
    View,
    Result,
};

struct Var {
    std::string name;
    Kind kind = Kind::Token;
    bool live = true;
    bool covered = false;
    bool fixed = false;
    bool field_touched = false;
    bool loop_pinned = false;
    bool read_by_defer = false;
    int path = 0;
    int origin = -1;
    int uses_left = 0;
};

struct FunctionSignature {
    std::string name;
    std::vector<Kind> params;
    ReturnKind returns = ReturnKind::Unit;
};

struct ProgramState {
    int next_id = 1;
    int next_name = 0;
    std::vector<FunctionSignature> functions;
};

[[nodiscard]] inline bool is_owned(Kind kind) {
    return kind == Kind::Token || kind == Kind::Pair || kind == Kind::Maybe || kind == Kind::Lin ||
        kind == Kind::Array;
}

[[nodiscard]] inline bool is_borrow(Kind kind) {
    return kind == Kind::SharedRef || kind == Kind::MutRef || kind == Kind::View;
}

}
