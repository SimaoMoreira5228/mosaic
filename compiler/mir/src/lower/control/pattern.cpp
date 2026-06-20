#include <array>
#include <variant>

#include "lower/expr/adt.hpp"
#include "lower/lowerer.hpp"
#include "types/adt/variant.hpp"

namespace mosaic::mir {

namespace {

constexpr std::size_t max_pattern_depth = 256;

struct StructTarget {
    sema::VariantRef variant;
    sema::DefId adt;
};

StructTarget struct_target(
    const sema::Package& package,
    const sema::Typed& typed,
    const sema::Resolution& resolution
) {
    StructTarget target;
    const bool is_def =
        resolution.kind == sema::ResKind::Item || resolution.kind == sema::ResKind::Builtin;

    if (is_def) {
        target.variant = sema::variant_of(package, typed.adts, sema::DefId{resolution.id});
        target.adt = target.variant.adt;
        if (!target.variant.valid() &&
            package.defs[sema::DefId{resolution.id}].kind == sema::DefKind::Struct) {
            target.adt = sema::DefId{resolution.id};
        }
    } else if (resolution.kind == sema::ResKind::SelfType) {
        target.adt = sema::DefId{resolution.id};
    }
    return target;
}

std::optional<std::uint32_t>
field_index(std::span<const sema::Payload> payloads, base::Symbol name) {
    for (std::uint32_t i = 0; i < payloads.size(); ++i) {
        if (payloads[i].name == name) {
            return i;
        }
    }
    return std::nullopt;
}

}

CtorTarget FunctionLowerer::ctor_of(const sema::Resolution& resolution) const {
    const bool is_def =
        resolution.kind == sema::ResKind::Item || resolution.kind == sema::ResKind::Builtin;
    if (!is_def) {
        return CtorTarget{};
    }

    const sema::VariantRef variant =
        sema::variant_of(package_, typed_.adts, sema::DefId{resolution.id});
    return CtorTarget{.variant = variant, .is_ctor = variant.valid()};
}

Place FunctionLowerer::variant_field(
    const Place& place,
    sema::TypeRef type,
    sema::VariantRef variant,
    std::uint32_t field,
    sema::TypeRef& field_type
) {
    const sema::AdtInfo* info = adt_info_of(typed_, body_.types, type);
    const auto payloads = info != nullptr ? payloads_of(typed_, *info, true, variant.index)
                                          : std::span<const sema::Payload>();

    field_type = primitive(sema::TypeKind::Error);
    if (info == nullptr || field >= payloads.size()) {
        return place;
    }

    field_type = instantiate_payload(body_.types, *info, type, payloads[field].type);
    const Place cast = builder_.project(
        place,
        Projection{.kind = ProjectionKind::Downcast, .value = variant.index, .type = type}
    );
    return builder_.project(
        cast,
        Projection{.kind = ProjectionKind::Field, .value = field, .type = field_type}
    );
}

Place FunctionLowerer::struct_field(
    const Place& place,
    sema::TypeRef type,
    std::uint32_t field,
    sema::TypeRef& field_type
) {
    const sema::AdtInfo* info = adt_info_of(typed_, body_.types, type);
    field_type = primitive(sema::TypeKind::Error);
    if (info == nullptr || field >= typed_.adts.fields(*info).size()) {
        return place;
    }

    field_type =
        instantiate_payload(body_.types, *info, type, typed_.adts.fields(*info)[field].type);
    return builder_.project(
        place,
        Projection{.kind = ProjectionKind::Field, .value = field, .type = field_type}
    );
}

bool FunctionLowerer::has_bindings(front::PatternId id, std::size_t depth) const {
    if (!id.valid() || depth >= max_pattern_depth) {
        return false;
    }

    const front::PatternData& data = ast_.patterns[id].data;

    if (std::holds_alternative<front::BindingPattern>(data)) {
        return res_.patterns[id.value].kind == sema::ResKind::Local;
    }
    if (const auto* variant = std::get_if<front::VariantPattern>(&data)) {
        for (const front::PatternId element : ast_.pattern_lists[variant->elements]) {
            if (has_bindings(element, depth + 1)) {
                return true;
            }
        }
        return false;
    }
    if (const auto* record = std::get_if<front::StructPattern>(&data)) {
        const auto fields = ast_.field_patterns[record->fields];
        for (std::uint32_t i = 0; i < fields.size(); ++i) {
            const bool shorthand = !fields[i].pattern.valid() &&
                res_.field_patterns[record->fields.start + i].kind == sema::ResKind::Local;
            if (shorthand || has_bindings(fields[i].pattern, depth + 1)) {
                return true;
            }
        }
        return false;
    }
    if (const auto* alternatives = std::get_if<front::OrPattern>(&data)) {
        for (const front::PatternId alternative : ast_.pattern_lists[alternatives->alternatives]) {
            if (has_bindings(alternative, depth + 1)) {
                return true;
            }
        }
    }
    return false;
}

void FunctionLowerer::test_variant(const Place& place, std::uint32_t variant, BlockId fail) {
    const sema::TypeRef discriminant_type = primitive(sema::TypeKind::Isize);
    const LocalId discriminant = new_temp(discriminant_type);
    const base::Span span;

    builder_.emit(
        span,
        Assign{.dest = builder_.place(discriminant), .value = Discriminant{.place = place}}
    );

    const BlockId next = builder_.new_block();
    const std::array<SwitchCase, 1> arms{SwitchCase{.value = variant, .target = next}};
    builder_.terminate(
        span,
        Switch{
            .discriminant = operand_of(builder_.place(discriminant), discriminant_type),
            .cases = body_.cases.add(arms),
            .otherwise = fail,
        }
    );
    static_cast<void>(builder_.enter(next));
}

void FunctionLowerer::test_literal(
    const front::LiteralPattern& pattern,
    const Place& place,
    sema::TypeRef type,
    BlockId fail,
    base::Span span
) {
    const sema::TypeKind literal_kind = kind(type);
    const bool switchable = sema::is_integer(literal_kind) ||
        literal_kind == sema::TypeKind::Bool || literal_kind == sema::TypeKind::Char;

    if (switchable) {
        std::uint64_t value = pattern.literal.integer();
        if (pattern.literal.kind == front::LiteralKind::Char) {
            value = pattern.literal.scalar();
        } else if (pattern.literal.kind == front::LiteralKind::True) {
            value = 1;
        } else if (pattern.literal.kind == front::LiteralKind::False) {
            value = 0;
        } else if (pattern.negated) {
            value = 0 - value;
        }

        const BlockId next = builder_.new_block();
        const std::array<SwitchCase, 1> arms{SwitchCase{.value = value, .target = next}};
        builder_.terminate(
            span,
            Switch{
                .discriminant = operand_of(place, type),
                .cases = body_.cases.add(arms),
                .otherwise = fail,
            }
        );
        static_cast<void>(builder_.enter(next));
        return;
    }

    const sema::TypeRef boolean = primitive(sema::TypeKind::Bool);
    const LocalId equal = new_temp(boolean);
    const Operand literal =
        builder_.constant_operand(literal_constant(pattern.literal, type, pattern.negated));
    builder_.emit(
        span,
        Assign{
            .dest = builder_.place(equal),
            .value = Binary{
                .op = BinaryOp::Eq,
                .lhs = operand_of(place, type),
                .rhs = literal,
            },
        }
    );

    const BlockId next = builder_.new_block();
    builder_.terminate(
        span,
        Branch{
            .condition = operand_of(builder_.place(equal), boolean),
            .then_block = next,
            .else_block = fail,
        }
    );
    static_cast<void>(builder_.enter(next));
}

void FunctionLowerer::test_constructor(
    front::PatternId id,
    const sema::Resolution& resolution,
    std::span<const front::PatternId> elements,
    const Place& place,
    sema::TypeRef type,
    BlockId fail
) {
    const CtorTarget target = ctor_of(resolution);
    if (!target.is_ctor) {
        report_unsupported(ast_.patterns[id].span, "this pattern");
        return;
    }

    sema::TypeRef actual = type;
    const Place base = peeled(place, actual);
    const sema::AdtInfo* info = typed_.adts.find(target.variant.adt);
    if (info != nullptr && info->count > 1) {
        test_variant(base, target.variant.index, fail);
    }

    for (std::uint32_t i = 0; i < elements.size(); ++i) {
        sema::TypeRef field_type;
        const Place field = variant_field(base, actual, target.variant, i, field_type);
        test_pattern(elements[i], field, field_type, fail);
    }
}

void FunctionLowerer::test_struct_pattern(
    front::PatternId id,
    const front::StructPattern& pattern,
    const Place& place,
    sema::TypeRef type,
    BlockId fail
) {
    const StructTarget target = struct_target(package_, typed_, res_.patterns[id.value]);
    const sema::AdtInfo* info = typed_.adts.find(target.adt);
    if (info == nullptr) {
        report_unsupported(ast_.patterns[id].span, "this pattern");
        return;
    }

    sema::TypeRef actual = type;
    const Place base = peeled(place, actual);
    if (target.variant.valid() && info->count > 1) {
        test_variant(base, target.variant.index, fail);
    }

    const auto payloads = payloads_of(typed_, *info, target.variant.valid(), target.variant.index);
    for (const front::FieldPattern& field : ast_.field_patterns[pattern.fields]) {
        const std::optional<std::uint32_t> index = field_index(payloads, field.name);
        if (!index || !field.pattern.valid()) {
            continue;
        }

        sema::TypeRef field_type;
        const Place sub = target.variant.valid()
            ? variant_field(base, actual, target.variant, *index, field_type)
            : struct_field(base, actual, *index, field_type);
        test_pattern(field.pattern, sub, field_type, fail);
    }
}

void FunctionLowerer::test_or_pattern(
    front::PatternId id,
    const front::OrPattern& pattern,
    const Place& place,
    sema::TypeRef type,
    BlockId fail
) {
    const auto alternatives = ast_.pattern_lists[pattern.alternatives];
    const bool binds = has_bindings(id, 0);
    const sema::TypeRef usize = primitive(sema::TypeKind::Usize);
    const LocalId choice = binds ? new_temp(usize) : LocalId{};
    const BlockId matched = builder_.new_block();
    const base::Span span = ast_.patterns[id].span;

    for (std::size_t i = 0; i < alternatives.size(); ++i) {
        const bool last = i + 1 == alternatives.size();
        const BlockId next = last ? fail : builder_.new_block();

        test_pattern(alternatives[i], place, type, next);
        if (binds) {
            builder_.emit(
                span,
                Assign{
                    .dest = builder_.place(choice),
                    .value = Use{.operand = int_operand(i, usize)},
                }
            );
        }
        builder_.terminate(span, Goto{.target = matched});

        if (!last) {
            static_cast<void>(builder_.enter(next));
        }
    }

    static_cast<void>(builder_.enter(matched));
    if (binds) {
        choices_.push_back(OrChoice{.pattern = id, .local = choice});
    }
}

void FunctionLowerer::test_pattern(
    front::PatternId id,
    const Place& place,
    sema::TypeRef type,
    BlockId fail
) {
    if (!live() || !id.valid()) {
        return;
    }

    const DepthGuard guard(*this);
    if (!guard.ok()) {
        report(lower_error::depth, ast_.patterns[id].span, "pattern nesting is too deep");
        return;
    }

    const front::Pattern& pattern = ast_.patterns[id];
    const sema::Resolution& resolution = res_.patterns[id.value];

    if (std::holds_alternative<front::BindingPattern>(pattern.data)) {
        if (resolution.kind == sema::ResKind::Builtin) {
            test_constructor(id, resolution, {}, place, type, fail);
        }
    } else if (const auto* literal = std::get_if<front::LiteralPattern>(&pattern.data)) {
        sema::TypeRef actual = type;
        const Place base = peeled(place, actual);
        test_literal(*literal, base, actual, fail, pattern.span);
    } else if (std::holds_alternative<front::PathPattern>(pattern.data)) {
        test_constructor(id, resolution, {}, place, type, fail);
    } else if (const auto* variant = std::get_if<front::VariantPattern>(&pattern.data)) {
        test_constructor(id, resolution, ast_.pattern_lists[variant->elements], place, type, fail);
    } else if (const auto* record = std::get_if<front::StructPattern>(&pattern.data)) {
        test_struct_pattern(id, *record, place, type, fail);
    } else if (const auto* alternatives = std::get_if<front::OrPattern>(&pattern.data)) {
        test_or_pattern(id, *alternatives, place, type, fail);
    }
}

void FunctionLowerer::bind_local(
    std::uint32_t local,
    const Place& place,
    sema::TypeRef type,
    base::Span span,
    front::BindingMode mode
) {
    const LocalId target = local_of(local);
    if (mode != front::BindingMode::Value) {
        builder_.emit(
            span,
            Assign{
                .dest = builder_.place(target),
                .value = Borrow{
                    .kind =
                        mode == front::BindingMode::RefMut ? BorrowKind::Mut : BorrowKind::Shared,
                    .place = place,
                },
            }
        );
        return;
    }

    Operand value = operand_of(place, type);
    if (guard_peek_ && value.kind == OperandKind::Move) {
        value.kind = OperandKind::Copy;
        guard_peeked_move_ = true;
    }

    assign(
        builder_.place(target),
        body_.locals[target.value].type,
        Use{.operand = value},
        type,
        span
    );
}

void FunctionLowerer::bind_constructor(
    const sema::Resolution& resolution,
    std::span<const front::PatternId> elements,
    const Place& place,
    sema::TypeRef type
) {
    const CtorTarget target = ctor_of(resolution);
    if (!target.is_ctor) {
        return;
    }

    sema::TypeRef actual = type;
    const Place base = peeled(place, actual);
    for (std::uint32_t i = 0; i < elements.size(); ++i) {
        sema::TypeRef field_type;
        const Place field = variant_field(base, actual, target.variant, i, field_type);
        bind_pattern(elements[i], field, field_type);
    }
}

void FunctionLowerer::bind_struct_pattern(
    front::PatternId id,
    const front::StructPattern& pattern,
    const Place& place,
    sema::TypeRef type
) {
    const StructTarget target = struct_target(package_, typed_, res_.patterns[id.value]);
    const sema::AdtInfo* info = typed_.adts.find(target.adt);
    if (info == nullptr) {
        return;
    }

    sema::TypeRef actual = type;
    const Place base = peeled(place, actual);
    const auto payloads = payloads_of(typed_, *info, target.variant.valid(), target.variant.index);
    const auto fields = ast_.field_patterns[pattern.fields];

    for (std::uint32_t i = 0; i < fields.size(); ++i) {
        const std::optional<std::uint32_t> index = field_index(payloads, fields[i].name);
        if (!index) {
            continue;
        }

        sema::TypeRef field_type;
        const Place sub = target.variant.valid()
            ? variant_field(base, actual, target.variant, *index, field_type)
            : struct_field(base, actual, *index, field_type);

        if (fields[i].pattern.valid()) {
            bind_pattern(fields[i].pattern, sub, field_type);
            continue;
        }

        const sema::Resolution& shorthand = res_.field_patterns[pattern.fields.start + i];
        if (shorthand.kind == sema::ResKind::Local) {
            bind_local(shorthand.id, sub, field_type, fields[i].span);
        }
    }
}

void FunctionLowerer::bind_or_pattern(
    front::PatternId id,
    const front::OrPattern& pattern,
    const Place& place,
    sema::TypeRef type
) {
    LocalId choice;
    for (const OrChoice& candidate : choices_) {
        if (candidate.pattern == id) {
            choice = candidate.local;
        }
    }
    if (!choice.valid()) {
        return;
    }

    const auto alternatives = ast_.pattern_lists[pattern.alternatives];
    const sema::TypeRef usize = primitive(sema::TypeKind::Usize);
    const base::Span span = ast_.patterns[id].span;
    const BlockId join = builder_.new_block();

    std::vector<BlockId> blocks;
    std::vector<SwitchCase> arms;
    for (std::size_t i = 0; i < alternatives.size(); ++i) {
        blocks.push_back(builder_.new_block());
        if (i + 1 < alternatives.size()) {
            arms.push_back(SwitchCase{.value = i, .target = blocks.back()});
        }
    }

    builder_.terminate(
        span,
        Switch{
            .discriminant = operand_of(builder_.place(choice), usize),
            .cases = body_.cases.add(arms),
            .otherwise = blocks.back(),
        }
    );

    for (std::size_t i = 0; i < alternatives.size(); ++i) {
        if (builder_.enter(blocks[i])) {
            bind_pattern(alternatives[i], place, type);
            builder_.terminate(span, Goto{.target = join});
        }
    }
    static_cast<void>(builder_.enter(join));
}

void FunctionLowerer::bind_pattern(front::PatternId id, const Place& place, sema::TypeRef type) {
    if (!live() || !id.valid()) {
        return;
    }

    const front::Pattern& pattern = ast_.patterns[id];
    const sema::Resolution& resolution = res_.patterns[id.value];

    if (const auto* binding = std::get_if<front::BindingPattern>(&pattern.data)) {
        if (resolution.kind == sema::ResKind::Local) {
            bind_local(resolution.id, place, type, pattern.span, binding->mode);
        }
    } else if (const auto* variant = std::get_if<front::VariantPattern>(&pattern.data)) {
        bind_constructor(resolution, ast_.pattern_lists[variant->elements], place, type);
    } else if (const auto* record = std::get_if<front::StructPattern>(&pattern.data)) {
        bind_struct_pattern(id, *record, place, type);
    } else if (const auto* alternatives = std::get_if<front::OrPattern>(&pattern.data)) {
        bind_or_pattern(id, *alternatives, place, type);
    }
}

void FunctionLowerer::register_pattern_drops(front::PatternId id, std::size_t depth) {
    if (!ctx_.has_drop_types || !id.valid() || depth >= max_pattern_depth || !live()) {
        return;
    }

    const front::Pattern& pattern = ast_.patterns[id];
    const sema::Resolution& resolution = res_.patterns[id.value];

    if (const auto* binding = std::get_if<front::BindingPattern>(&pattern.data)) {
        const LocalId local = local_of(resolution.id);
        if (binding->mode == front::BindingMode::Value && resolution.kind == sema::ResKind::Local &&
            copy_.has_drop(body_.locals[local.value].type)) {
            register_drop(local, pattern.span);
        }
    } else if (const auto* variant = std::get_if<front::VariantPattern>(&pattern.data)) {
        for (const front::PatternId element : ast_.pattern_lists[variant->elements]) {
            register_pattern_drops(element, depth + 1);
        }
    } else if (const auto* record = std::get_if<front::StructPattern>(&pattern.data)) {
        const auto fields = ast_.field_patterns[record->fields];
        for (std::uint32_t i = 0; i < fields.size(); ++i) {
            const sema::Resolution& shorthand = res_.field_patterns[record->fields.start + i];
            const LocalId local = local_of(shorthand.id);
            if (fields[i].pattern.valid()) {
                register_pattern_drops(fields[i].pattern, depth + 1);
            } else if (
                shorthand.kind == sema::ResKind::Local &&
                copy_.has_drop(body_.locals[local.value].type)
            ) {
                register_drop(local, fields[i].span);
            }
        }
    } else if (const auto* alternatives = std::get_if<front::OrPattern>(&pattern.data)) {
        const auto list = ast_.pattern_lists[alternatives->alternatives];
        if (!list.empty()) {
            register_pattern_drops(list[0], depth + 1);
        }
    }
}

}
