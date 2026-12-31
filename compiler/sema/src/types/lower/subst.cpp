#include "types/lower/subst.hpp"

#include "types/lower/infer.hpp"

namespace mosaic::sema {

void Substitution::add(
    std::uint32_t unit,
    std::uint32_t start,
    std::span<const TypeRef> replacements
) {
    ranges_.push_back(
        Range{
            .unit = unit,
            .start = start,
            .count = static_cast<std::uint32_t>(replacements.size()),
            .offset = static_cast<std::uint32_t>(replacements_.size()),
        }
    );
    replacements_.insert(replacements_.end(), replacements.begin(), replacements.end());
}

TypeRef Substitution::apply(TypeRef type) {
    return run(type, 0);
}

TypeRef Substitution::run(TypeRef type, std::size_t depth) {
    constexpr TypeRef error = TypeTable::primitive(TypeKind::Error);

    if (depth >= max_type_depth) {
        return error;
    }

    const TypeNode node = types_.node(type);

    switch (node.kind) {
    case TypeKind::Ref:
    case TypeKind::RefMut:
        return types_.ref(run(TypeRef{node.a}, depth + 1), node.kind == TypeKind::RefMut);
    case TypeKind::Raw:
        return types_.raw(run(TypeRef{node.a}, depth + 1));
    case TypeKind::Slice:
    case TypeKind::SliceMut:
        return types_.slice(run(TypeRef{node.a}, depth + 1), node.kind == TypeKind::SliceMut);
    case TypeKind::Array:
        return types_.array_with_length(
            run(TypeRef{node.a}, depth + 1),
            run(types_.array_length_type(type), depth + 1)
        );
    case TypeKind::Adt:
    case TypeKind::Fn:
    case TypeKind::FnOnce: {
        const bool signature = is_fn_signature(node.kind);
        const TypeRef ret = signature ? run(TypeRef{node.a}, depth + 1) : TypeRef{};
        const std::size_t mark = scratch_.size();

        for (std::size_t i = 0; i < node.c; ++i) {
            const TypeRef arg = types_.args_of(node)[i];
            scratch_.push_back(run(arg, depth + 1));
        }

        const auto done = std::span<const TypeRef>(scratch_).subspan(mark);
        TypeRef result;
        if (node.kind == TypeKind::Adt) {
            result = types_.adt(DefId{node.a}, done);
        } else if (node.kind == TypeKind::FnOnce) {
            result = types_.fn_once(done, ret);
        } else {
            result = types_.fn(done, ret);
        }

        scratch_.resize(mark);
        return result;
    }
    case TypeKind::Param:
    case TypeKind::ConstParam:
        for (const Range& range : ranges_) {
            const bool inside =
                node.b == range.unit && node.a >= range.start && node.a - range.start < range.count;
            if (inside) {
                return replacements_[range.offset + (node.a - range.start)];
            }
        }
        return type;
    case TypeKind::SelfParam:
        return self_.valid() ? self_ : type;
    default:
        return type;
    }
}

}
