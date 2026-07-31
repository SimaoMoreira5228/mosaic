#include "types/drop.hpp"

namespace mosaic::interp {

DropShapes::DropShapes(TypeStore& types, Layouts& layouts, const mir::Env& env) :
    types_(types), layouts_(layouts), env_(env) {
    const auto name = env.interner.find("drop");
    has_drop_name_ = name.has_value();
    if (name) {
        drop_name_ = *name;
    }
}

sema::DefId DropShapes::user_drop(RType type) const {
    if (!has_drop_name_ || types_.kind(type) != sema::TypeKind::Adt) {
        return sema::DefId{};
    }

    const sema::DefId member =
        env_.package.members.find(sema::DefId{types_.node(type).a}, drop_name_);
    if (!member.valid() || env_.package.defs[member].kind != sema::DefKind::Method) {
        return sema::DefId{};
    }
    return member;
}

bool DropShapes::is_aggregate(RType type) const {
    const sema::TypeKind kind = types_.kind(type);
    return kind == sema::TypeKind::Adt || kind == sema::TypeKind::Closure ||
        kind == sema::TypeKind::Array;
}

bool DropShapes::needs_drop(RType type) {
    if (!type.valid()) {
        return false;
    }

    if (type.value >= verdicts_.size()) {
        verdicts_.resize(types_.size(), Verdict::Unknown);
    }

    const Verdict known = verdicts_[type.value];
    if (known == Verdict::Yes) {
        return true;
    }
    if (known != Verdict::Unknown) {
        return false;
    }

    verdicts_[type.value] = Verdict::Computing;
    const bool result = compute(type);
    verdicts_[type.value] = result ? Verdict::Yes : Verdict::No;
    return result;
}

bool DropShapes::compute(RType type) {
    if (user_drop(type).valid()) {
        return true;
    }

    if (types_.kind(type) == sema::TypeKind::Array) {
        return needs_drop(types_.inner(type));
    }

    if (!is_aggregate(type)) {
        return false;
    }

    const Layout layout = layouts_.of(type);
    if (!layout.ok() || layout.is_union) {
        return false;
    }

    for (std::uint32_t variant = 0; variant < layout.variants; ++variant) {
        const std::uint32_t count = layouts_.field_count(layout, variant);
        for (std::uint32_t i = 0; i < count; ++i) {
            if (needs_drop(layouts_.field(layout, variant, i).type)) {
                return true;
            }
        }
    }
    return false;
}

}
