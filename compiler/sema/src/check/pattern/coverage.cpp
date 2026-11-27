#include "check/pattern/coverage.hpp"

#include <functional>
#include <string_view>
#include <variant>

#include "types/adt/variant.hpp"

namespace mosaic::sema {

namespace {

constexpr std::size_t max_coverage_depth = 512;
constexpr std::size_t max_reachability_arms = 512;

}

Coverage::Head Coverage::head_of(front::PatternId pattern) const {
    if (!pattern.valid()) {
        return Head{};
    }

    const front::PatternData& data = ast_.patterns[pattern].data;
    const Resolution& resolution = resolution_.of(pattern);
    const bool is_def = resolution.kind == ResKind::Item || resolution.kind == ResKind::Builtin;
    const VariantRef variant =
        is_def ? variant_of(package_, typed_.adts, DefId{resolution.id}) : VariantRef{};
    const Head variant_head = Head::of(HeadKind::Variant, variant.index, 0, variant.adt);

    if (std::holds_alternative<front::BindingPattern>(data)) {
        return variant.valid() ? variant_head : Head{};
    }

    if (const auto* literal = std::get_if<front::LiteralPattern>(&data)) {
        const front::Literal& value = literal->literal;

        switch (value.kind) {
        case front::LiteralKind::True:
            return Head::of(HeadKind::Bool, 1);
        case front::LiteralKind::False:
            return Head::of(HeadKind::Bool, 0);
        case front::LiteralKind::String:
        case front::LiteralKind::CString:
            return Head::of(
                HeadKind::Literal,
                static_cast<std::uint32_t>(value.kind),
                std::hash<std::string_view>{}(ast_.strings[value.bytes()])
            );
        default:
            return Head::of(
                HeadKind::Literal,
                static_cast<std::uint32_t>(value.kind),
                literal->negated ? ~value.bits() : value.bits()
            );
        }
    }

    if (std::holds_alternative<front::PathPattern>(data) ||
        std::holds_alternative<front::VariantPattern>(data)) {
        if (variant.valid()) {
            return variant_head;
        }
        return is_def ? Head::of(HeadKind::Literal, 1000, pattern.value) : Head{};
    }

    if (std::holds_alternative<front::StructPattern>(data)) {
        if (variant.valid()) {
            return variant_head;
        }

        const bool is_struct = is_def &&
            (package_.defs[DefId{resolution.id}].kind == DefKind::Struct ||
             typed_.prelude.is_tuple(DefId{resolution.id}));
        const DefId def =
            resolution.kind == ResKind::SelfType || is_struct ? DefId{resolution.id} : DefId{};
        return def.valid() ? Head::of(HeadKind::Struct, 0, 0, def) : Head{};
    }

    if (std::holds_alternative<front::OrPattern>(data)) {
        return Head::of(HeadKind::Or);
    }

    return Head{};
}

bool Coverage::same(const Head& lhs, const Head& rhs) {
    return lhs.kind == rhs.kind && lhs.id == rhs.id && lhs.bits == rhs.bits && lhs.adt == rhs.adt;
}

std::span<const Payload> Coverage::payload_of(const Head& head) const {
    const AdtInfo* info = typed_.adts.find(head.adt);
    if (info == nullptr) {
        return {};
    }

    if (head.kind == HeadKind::Variant && head.id < info->count) {
        return typed_.adts.payload(typed_.adts.variants_of(*info)[head.id]);
    }
    if (head.kind == HeadKind::Struct && !info->is_enum) {
        return typed_.adts.fields(*info);
    }
    return {};
}

std::size_t Coverage::arity_of(const Head& head) const {
    return payload_of(head).size();
}

Coverage::Row Coverage::expand(front::PatternId pattern, const Head& head) const {
    Row row(arity_of(head), front::PatternId{});
    if (!pattern.valid()) {
        return row;
    }

    const front::PatternData& data = ast_.patterns[pattern].data;

    if (const auto* variant = std::get_if<front::VariantPattern>(&data)) {
        const auto elements = ast_.pattern_lists[variant->elements];
        for (std::size_t i = 0; i < elements.size() && i < row.size(); ++i) {
            row[i] = elements[i];
        }
    } else if (const auto* record = std::get_if<front::StructPattern>(&data)) {
        const auto payload = payload_of(head);

        for (const front::FieldPattern& field : ast_.field_patterns[record->fields]) {
            for (std::size_t i = 0; i < payload.size(); ++i) {
                if (payload[i].name == field.name) {
                    row[i] = field.pattern;
                }
            }
        }
    }

    return row;
}

Coverage::Matrix Coverage::flatten(const Matrix& rows) const {
    Matrix result;
    std::vector<Row> pending(rows.rbegin(), rows.rend());

    while (!pending.empty()) {
        Row row = std::move(pending.back());
        pending.pop_back();

        if (head_of(row[0]).kind != HeadKind::Or) {
            result.push_back(std::move(row));
            continue;
        }

        const auto& alternatives = std::get<front::OrPattern>(ast_.patterns[row[0]].data);
        const auto list = ast_.pattern_lists[alternatives.alternatives];

        for (std::size_t i = list.size(); i > 0; --i) {
            Row next = row;
            next[0] = list[i - 1];
            pending.push_back(std::move(next));
        }
    }

    return result;
}

Coverage::Matrix Coverage::specialize(const Matrix& rows, const Head& head) const {
    const std::size_t arity = arity_of(head);
    Matrix result;

    for (const Row& row : rows) {
        const Head first = head_of(row[0]);
        Row next;

        if (first.kind == HeadKind::Wild) {
            next.assign(arity, front::PatternId{});
        } else if (same(first, head)) {
            next = expand(row[0], head);
        } else {
            continue;
        }

        next.insert(next.end(), row.begin() + 1, row.end());
        result.push_back(std::move(next));
    }

    return result;
}

bool Coverage::useful(const Matrix& rows, const Row& query, std::size_t depth) const {
    if (depth > max_coverage_depth) {
        return false;
    }
    if (query.empty()) {
        return rows.empty();
    }

    const Matrix flat = flatten(rows);
    const Head first = head_of(query[0]);

    if (first.kind == HeadKind::Or) {
        const auto& alternatives = std::get<front::OrPattern>(ast_.patterns[query[0]].data);

        for (const front::PatternId alternative : ast_.pattern_lists[alternatives.alternatives]) {
            Row next = query;
            next[0] = alternative;
            if (useful(flat, next, depth + 1)) {
                return true;
            }
        }
        return false;
    }

    if (first.kind != HeadKind::Wild) {
        Row next = expand(query[0], first);
        next.insert(next.end(), query.begin() + 1, query.end());
        return useful(specialize(flat, first), next, depth + 1);
    }

    std::vector<Head> present;
    for (const Row& row : flat) {
        const Head head = head_of(row[0]);
        if (head.kind == HeadKind::Wild) {
            continue;
        }

        bool known = false;
        for (const Head& other : present) {
            known = known || same(other, head);
        }
        if (!known) {
            present.push_back(head);
        }
    }

    std::vector<Head> signature;
    if (!present.empty()) {
        const Head& sample = present.front();
        const AdtInfo* info = typed_.adts.find(sample.adt);

        if (sample.kind == HeadKind::Variant && info != nullptr && present.size() == info->count) {
            for (std::uint32_t i = 0; i < info->count; ++i) {
                signature.push_back(Head::of(HeadKind::Variant, i, 0, sample.adt));
            }
        } else if (sample.kind == HeadKind::Bool && present.size() == 2) {
            signature.push_back(Head::of(HeadKind::Bool, 0));
            signature.push_back(Head::of(HeadKind::Bool, 1));
        } else if (sample.kind == HeadKind::Struct) {
            signature.push_back(sample);
        }
    }

    if (!signature.empty()) {
        for (const Head& ctor : signature) {
            Row next(arity_of(ctor), front::PatternId{});
            next.insert(next.end(), query.begin() + 1, query.end());

            if (useful(specialize(flat, ctor), next, depth + 1)) {
                return true;
            }
        }
        return false;
    }

    Matrix fallback;
    for (const Row& row : flat) {
        if (head_of(row[0]).kind == HeadKind::Wild) {
            fallback.emplace_back(row.begin() + 1, row.end());
        }
    }

    return useful(fallback, Row(query.begin() + 1, query.end()), depth + 1);
}

bool Coverage::useful_ctor(const Matrix& rows, const Head& head) const {
    const Row query(arity_of(head), front::PatternId{});
    return useful(specialize(flatten(rows), head), query, 1);
}

CoverageReport
Coverage::analyze(std::span<const front::MatchArm> arms, DefId enum_def, bool is_bool) {
    CoverageReport report;
    Matrix rows;

    for (std::uint32_t i = 0; i < arms.size(); ++i) {
        const Row query{arms[i].pattern};

        if (arms.size() <= max_reachability_arms && !useful(rows, query, 0)) {
            report.unreachable.push_back(i);
        }
        if (!arms[i].guard.valid()) {
            rows.push_back(query);
        }
    }

    const Row wild{front::PatternId{}};
    report.exhaustive = !useful(rows, wild, 0);
    if (report.exhaustive) {
        return report;
    }

    const AdtInfo* info = typed_.adts.find(enum_def);
    if (info != nullptr && info->is_enum) {
        const auto variants = typed_.adts.variants_of(*info);

        for (std::uint32_t i = 0; i < variants.size(); ++i) {
            const Head head{.kind = HeadKind::Variant, .id = i, .adt = enum_def};
            if (useful_ctor(rows, head)) {
                report.missing_variants.push_back(variants[i].name);
            }
        }
    } else if (is_bool) {
        for (std::uint32_t value = 0; value < 2; ++value) {
            if (useful_ctor(rows, Head::of(HeadKind::Bool, value))) {
                report.missing_bools.push_back(value);
            }
        }
    }

    return report;
}

}
