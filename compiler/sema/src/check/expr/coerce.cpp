#include <format>

#include "check/body/checker.hpp"
#include "types/core/errors.hpp"

namespace mosaic::sema {

bool BodyChecker::coerce(TypeRef actual, TypeRef expected, base::Span span) {
    if (!actual.valid() || !expected.valid()) {
        return true;
    }

    const TypeRef from = infer_.resolve(actual);
    const TypeRef to = infer_.resolve(expected);
    if (from == to) {
        return true;
    }

    const TypeKind from_kind = types_.kind(from);
    const TypeKind to_kind = types_.kind(to);
    if (from_kind == TypeKind::Never || from_kind == TypeKind::Error ||
        to_kind == TypeKind::Error) {
        return true;
    }

    bool ok = false;
    if (from_kind == TypeKind::RefMut && to_kind == TypeKind::Ref) {
        ok = infer_.unify(types_.inner(from), types_.inner(to));
    } else if (
        to_kind == TypeKind::Slice &&
        (from_kind == TypeKind::SliceMut || from_kind == TypeKind::Array)
    ) {
        ok = infer_.unify(types_.element(from), types_.element(to));
    } else if (from_kind == TypeKind::CStringView && to_kind == TypeKind::Raw) {
        ok = types_.kind(types_.inner(to)) == TypeKind::CChar;
    } else if (is_reference(from_kind) && is_slice(to_kind)) {
        const TypeRef target = infer_.resolve(types_.inner(from));
        const bool matches = types_.kind(target) == TypeKind::Array &&
            (from_kind == TypeKind::RefMut || to_kind == TypeKind::Slice);
        ok = matches ? infer_.unify(types_.element(target), types_.element(to))
                     : infer_.unify(from, to);
    } else {
        ok = infer_.unify(from, to);
    }

    if (ok) {
        return true;
    }

    error(
        type_error::mismatch,
        span,
        std::format("mismatched types: expected `{}`, found `{}`", show(to), show(from))
    );
    return false;
}

TypeRef BodyChecker::join(TypeRef lhs, TypeRef rhs, base::Span span) {
    const TypeKind left = kind(lhs);
    const TypeKind right = kind(rhs);

    if (left == TypeKind::Never || left == TypeKind::Error) {
        return rhs;
    }
    if (right == TypeKind::Never || right == TypeKind::Error) {
        return lhs;
    }

    static_cast<void>(coerce(rhs, lhs, span));
    return lhs;
}

}
