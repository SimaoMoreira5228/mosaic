#pragma once

#include <cstdint>
#include <variant>

#include "ast/ids.hpp"
#include "ir/mir_ids.hpp"
#include "ir/place.hpp"
#include "ir/rvalue.hpp"
#include "ir/terminator.hpp"
#include "span.hpp"

namespace mosaic::mir {

enum class ObligationKind : std::uint8_t {
    Defer,
    ErrDefer,
    Drop,
};

enum class ObligationAction : std::uint8_t {
    Register,
    Run,
    Discharge,
};

struct Obligation {
    ObligationKind kind = ObligationKind::Defer;
    LocalId local = {};
    front::ExprId body = {};
    bool has_call = false;
    Callee callee = {};
    List<Operand> args = {};
    base::Span span = {};
};

struct Assign {
    Place dest;
    Rvalue value;
};

struct ObligationEvent {
    ObligationAction action = ObligationAction::Register;
    ObligationId id;
    base::Span point;
};

struct DropIfAvailable {
    Place place;
    bool run_glue = true;
    base::Span point;
};

struct RequireConsumed {
    Place place;
    base::Span exit;
    bool overwrite = false;
};

struct MarkConsumed {
    Place place;
};

struct StorageDead {
    Place place;
};

using StatementData = std::
    variant<Assign, ObligationEvent, DropIfAvailable, RequireConsumed, MarkConsumed, StorageDead>;

struct Statement {
    base::Span span;
    StatementData data;
};

}
