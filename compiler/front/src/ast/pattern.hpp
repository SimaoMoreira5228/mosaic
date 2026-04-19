#pragma once

#include <cstdint>
#include <variant>

#include "ast/ids.hpp"
#include "ast/literal.hpp"
#include "interner.hpp"
#include "span.hpp"

namespace mosaic::front {

struct WildcardPattern {};

enum class BindingMode : std::uint8_t {
    Value,
    Ref,
    RefMut,
};

struct BindingPattern {
    base::Symbol name;
    bool is_mut = false;
    BindingMode mode = BindingMode::Value;
    base::Span name_span{};
};

struct LiteralPattern {
    Literal literal;
    bool negated = false;
};

struct PathPattern {
    List<base::Symbol> segments;
};

struct VariantPattern {
    List<base::Symbol> segments;
    List<PatternId> elements;
};

struct FieldPattern {
    base::Span span;
    base::Symbol name;
    PatternId pattern;
    base::Span name_span{};
};

struct StructPattern {
    List<base::Symbol> segments;
    List<FieldPattern> fields;
    bool has_rest = false;
};

struct OrPattern {
    List<PatternId> alternatives;
};

struct ErrorPattern {};

using PatternData = std::variant<
    WildcardPattern,
    BindingPattern,
    LiteralPattern,
    PathPattern,
    VariantPattern,
    StructPattern,
    OrPattern,
    ErrorPattern>;

struct Pattern {
    base::Span span;
    PatternData data;
};

}
