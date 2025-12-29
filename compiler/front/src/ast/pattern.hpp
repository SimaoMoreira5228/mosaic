#pragma once

#include <variant>

#include "ast/ids.hpp"
#include "ast/literal.hpp"
#include "interner.hpp"
#include "span.hpp"

namespace mosaic::front {

struct WildcardPattern {};

struct BindingPattern {
    base::Symbol name;
    bool is_mut = false;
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
