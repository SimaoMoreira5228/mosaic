#pragma once

#include <cstdint>
#include <variant>

#include "ast/ids.hpp"
#include "ir/mir_ids.hpp"
#include "ir/place.hpp"
#include "ir/rvalue.hpp"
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
    base::Span span = {};
};

struct Assign {
    Place dest;
    Rvalue value;
};

struct ObligationEvent {
    ObligationAction action = ObligationAction::Register;
    ObligationId id;
};

struct DropIfAvailable {
    Place place;
};

using StatementData = std::variant<Assign, ObligationEvent, DropIfAvailable>;

struct Statement {
    base::Span span;
    StatementData data;
};

}
