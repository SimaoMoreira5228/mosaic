#include <variant>

#include "resolve/item/resolver.hpp"

namespace mosaic::sema {

struct Resolver::PatternVisitor {
    Resolver& resolver;
    front::PatternId id;
    base::Span span;

    void operator()(const front::WildcardPattern&) const {
    }

    void operator()(const front::BindingPattern& pattern) const {
        resolver.resolve_binding_pattern(id, pattern);
    }

    void operator()(const front::LiteralPattern&) const {
    }

    void operator()(const front::PathPattern& pattern) const {
        resolver.resolve_pattern_path(id, span, pattern.segments);
    }

    void operator()(const front::VariantPattern& pattern) const {
        resolver.resolve_pattern_path(id, span, pattern.segments);

        for (const front::PatternId element : resolver.ast().pattern_lists[pattern.elements]) {
            resolver.resolve_pattern(element);
        }
    }

    void operator()(const front::StructPattern& pattern) const {
        resolver.resolve_pattern_path(id, span, pattern.segments);
        resolver.resolve_field_patterns(pattern.fields);
    }

    void operator()(const front::OrPattern& pattern) const {
        resolver.resolve_or_pattern(pattern);
    }

    void operator()(const front::ErrorPattern&) const {
    }
};

void Resolver::resolve_pattern(front::PatternId id) {
    if (!id.valid()) {
        return;
    }

    const DepthGuard guard(*this);
    const front::Pattern& pattern = ast().patterns[id];
    if (!guard.ok()) {
        report_depth(pattern.span);
        return;
    }

    std::visit(PatternVisitor{.resolver = *this, .id = id, .span = pattern.span}, pattern.data);
}

std::uint32_t
Resolver::bind_pattern_name(base::Symbol name, base::Span span, base::Span name_span, bool is_mut) {
    if (or_later_) {
        const std::uint32_t existing = scope_.lookup_since(name, or_start_);
        if (existing != Resolution::none) {
            return existing;
        }
    }

    return bind_local(name, span, name_span, LocalKind::Binding, is_mut || pattern_mut_);
}

void Resolver::resolve_binding_pattern(front::PatternId id, const front::BindingPattern& pattern) {
    const DefId builtin = package_.builtins.find(pattern.name);
    if (pattern.mode == front::BindingMode::Value && builtin.valid() &&
        builtin_kind(package_.defs[builtin]) == BuiltinKind::Variant) {
        out_.patterns[id.value] = Resolution{.kind = ResKind::Builtin, .id = builtin.value};
        return;
    }

    const base::Span span = ast().patterns[id].span;
    const std::uint32_t local =
        bind_pattern_name(pattern.name, span, pattern.name_span, pattern.is_mut);
    out_.patterns[id.value] = Resolution{.kind = ResKind::Local, .id = local};
}

void Resolver::resolve_pattern_path(
    front::PatternId id,
    base::Span span,
    front::List<base::Symbol> segments
) {
    const Resolution resolution =
        resolve_segments(span, ast().symbol_lists[segments], NameMode::Value);

    check_constructor_kind(resolution, span);
    out_.patterns[id.value] = resolution;
}

void Resolver::resolve_field_patterns(front::List<front::FieldPattern> fields) {
    const auto list = ast().field_patterns[fields];

    for (std::uint32_t i = 0; i < list.size(); ++i) {
        if (list[i].pattern.valid()) {
            resolve_pattern(list[i].pattern);
            continue;
        }

        const std::uint32_t local =
            bind_pattern_name(list[i].name, list[i].span, list[i].name_span, false);
        out_.field_patterns[fields.start + i] = Resolution{.kind = ResKind::Local, .id = local};
    }
}

void Resolver::resolve_or_pattern(const front::OrPattern& pattern) {
    const std::size_t saved_start = or_start_;
    const bool saved_later = or_later_;

    if (!saved_later) {
        or_start_ = scope_.entry_count();
    }

    bool first = true;
    for (const front::PatternId alternative : ast().pattern_lists[pattern.alternatives]) {
        or_later_ = saved_later || !first;
        resolve_pattern(alternative);
        first = false;
    }

    or_start_ = saved_start;
    or_later_ = saved_later;
}

}
