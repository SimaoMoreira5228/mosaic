#include "lower/expr/copy.hpp"

#include <variant>

#include "ast/ast.hpp"
#include "def/def.hpp"
#include "lower/expr/adt.hpp"
#include "types/adt/linear.hpp"

namespace mosaic::mir {

namespace {

constexpr std::size_t max_copy_depth = 16;

}

CopyOracle::CopyOracle(const LowerContext& context, sema::TypeTable& types) :
    context_(context), types_(types) {
}

bool CopyOracle::is_copy(sema::TypeRef type) {
    const auto found = cache_.find(type.value);
    if (found != cache_.end()) {
        return found->second;
    }

    cache_.emplace(type.value, false);
    const bool result = compute(type, 0);
    cache_[type.value] = result;
    return result;
}

bool CopyOracle::has_user_drop(sema::TypeRef type) const {
    if (!context_.has_drop_types || types_.kind(type) != sema::TypeKind::Adt) {
        return false;
    }

    const sema::Package& package = context_.resolved.package;
    const sema::DefId member = package.members.find(types_.adt_def(type), context_.drop_name);
    return member.valid() && package.defs[member].kind == sema::DefKind::Method;
}

bool CopyOracle::is_linear(sema::TypeRef type) {
    if (!context_.has_linear_types) {
        return false;
    }

    const auto found = linear_cache_.find(type.value);
    if (found != linear_cache_.end()) {
        return found->second;
    }

    const bool result = sema::is_linear_type(context_.typed, types_, type);
    linear_cache_.emplace(type.value, result);
    return result;
}

bool CopyOracle::needs_release(sema::TypeRef type) {
    return is_linear(type) || needs_drop(type);
}

bool CopyOracle::needs_drop(sema::TypeRef type) {
    if (!context_.has_drop_types || is_linear(type)) {
        return false;
    }

    const auto found = drop_cache_.find(type.value);
    if (found != drop_cache_.end()) {
        return found->second;
    }

    drop_cache_.emplace(type.value, false);
    const bool result = !is_copy(type) && compute_needs_drop(type, 0);
    drop_cache_[type.value] = result;
    return result;
}

bool CopyOracle::compute_needs_drop(sema::TypeRef type, std::size_t depth) {
    if (depth >= max_copy_depth) {
        return false;
    }

    const sema::TypeNode node = types_.node(type);

    switch (node.kind) {
    case sema::TypeKind::Param:
        return !param_is_copy(node);
    case sema::TypeKind::Array:
        return needs_drop_nested(sema::TypeRef{node.a}, depth);
    case sema::TypeKind::Distinct:
        return needs_drop_nested(sema::TypeRef{node.b}, depth);
    case sema::TypeKind::Adt:
        return adt_needs_drop(type, depth);
    case sema::TypeKind::Closure:
        return closure_needs_drop(node.a, depth);
    case sema::TypeKind::FnOnce:
        return false;
    default:
        return false;
    }
}

bool CopyOracle::needs_drop_nested(sema::TypeRef type, std::size_t depth) {
    return !is_copy(type) && compute_needs_drop(type, depth + 1);
}

bool CopyOracle::adt_needs_drop(sema::TypeRef type, std::size_t depth) {
    if (has_user_drop(type)) {
        return true;
    }

    const sema::Typed& typed = context_.typed;
    const sema::DefId def = types_.adt_def(type);

    if (typed.prelude.is_structural_wrapper(def)) {
        for (const sema::TypeRef arg : types_.args(type)) {
            if (needs_drop_nested(arg, depth)) {
                return true;
            }
        }
        return false;
    }

    if (context_.resolved.package.defs[def].kind == sema::DefKind::Builtin) {
        return false;
    }

    const sema::AdtInfo* info = adt_info_of(typed, types_, type);
    if (info == nullptr || info->is_union) {
        return false;
    }

    const auto any_payload = [&](std::span<const sema::Payload> payloads) {
        for (const sema::Payload& payload : payloads) {
            const sema::TypeRef actual = instantiate_payload(types_, *info, type, payload.type);
            if (needs_drop_nested(actual, depth)) {
                return true;
            }
        }
        return false;
    };

    if (!info->is_enum) {
        return any_payload(typed.adts.fields(*info));
    }

    for (const sema::VariantInfo& variant : typed.adts.variants_of(*info)) {
        if (any_payload(typed.adts.payload(variant))) {
            return true;
        }
    }
    return false;
}

bool CopyOracle::closure_needs_drop(std::uint32_t id, std::size_t depth) {
    const sema::ClosureInfo& info = context_.typed.closures.info(id);
    if (!info.is_move) {
        return false;
    }

    for (const sema::Capture& capture : context_.typed.closures.captures_of(info)) {
        if (needs_drop_nested(capture.type, depth)) {
            return true;
        }
    }
    return false;
}

bool CopyOracle::compute(sema::TypeRef type, std::size_t depth) {
    if (depth >= max_copy_depth) {
        return false;
    }

    const sema::TypeNode node = types_.node(type);

    switch (node.kind) {
    case sema::TypeKind::Error:
    case sema::TypeKind::String:
    case sema::TypeKind::RefMut:
    case sema::TypeKind::SliceMut:
    case sema::TypeKind::SelfParam:
    case sema::TypeKind::Infer:
        return false;
    case sema::TypeKind::Ref:
    case sema::TypeKind::Raw:
    case sema::TypeKind::Fn:
    case sema::TypeKind::Slice:
        return true;
    case sema::TypeKind::FnOnce:
        return false;
    case sema::TypeKind::Array:
        return compute(sema::TypeRef{node.a}, depth + 1);
    case sema::TypeKind::Adt:
        return adt_is_copy(type, depth);
    case sema::TypeKind::Param:
        return param_is_copy(node);
    case sema::TypeKind::Closure:
        return closure_is_copy(node.a, depth);
    case sema::TypeKind::Distinct:
        return compute(sema::TypeRef{node.b}, depth + 1);
    default:
        return true;
    }
}

bool CopyOracle::adt_is_copy(sema::TypeRef type, std::size_t depth) {
    const sema::Typed& typed = context_.typed;
    const sema::DefId def = types_.adt_def(type);

    if (typed.prelude.is_structural_wrapper(def)) {
        for (const sema::TypeRef arg : types_.args(type)) {
            if (!compute(arg, depth + 1)) {
                return false;
            }
        }
        return true;
    }

    const sema::Package& package = context_.resolved.package;
    if (package.defs[def].kind == sema::DefKind::Builtin) {
        return false;
    }

    bool declared = derives_copy(def);
    for (const sema::DefId interface : typed.prelude.defs_of(sema::InterfaceClass::Copy)) {
        declared = declared || typed.sigs.conforms(def, interface);
    }

    return declared && payloads_are_copy(type, depth);
}

bool CopyOracle::payloads_are_copy(sema::TypeRef type, std::size_t depth) {
    const sema::AdtInfo* info = adt_info_of(context_.typed, types_, type);
    if (info == nullptr) {
        return false;
    }

    const auto check = [&](std::span<const sema::Payload> payloads) {
        for (const sema::Payload& payload : payloads) {
            const sema::TypeRef actual = instantiate_payload(types_, *info, type, payload.type);
            if (!compute(actual, depth + 1)) {
                return false;
            }
        }
        return true;
    };

    if (!info->is_enum) {
        return check(context_.typed.adts.fields(*info));
    }

    for (const sema::VariantInfo& variant : context_.typed.adts.variants_of(*info)) {
        if (!check(context_.typed.adts.payload(variant))) {
            return false;
        }
    }
    return true;
}

bool CopyOracle::closure_is_copy(std::uint32_t id, std::size_t depth) {
    const sema::ClosureInfo& info = context_.typed.closures.info(id);

    for (const sema::Capture& capture : context_.typed.closures.captures_of(info)) {
        const bool copyable = info.is_move ? compute(capture.type, depth + 1) : !capture.mutated;
        if (!copyable) {
            return false;
        }
    }
    return true;
}

bool CopyOracle::param_is_copy(const sema::TypeNode& node) const {
    if (node.b == sema::builtin_unit) {
        return true;
    }

    const front::Ast& ast = context_.resolved.package.ast(node.b);
    const front::List<front::GenericParam> one{.start = node.a, .count = 1};
    const front::GenericParam& generic = ast.generic_params[one][0];

    for (const front::TypeId bound : ast.type_lists[generic.bounds]) {
        const auto* path = std::get_if<front::PathType>(&ast.types[bound].data);
        if (path == nullptr || path->segments.empty()) {
            continue;
        }

        const auto segments = ast.symbol_lists[path->segments];
        if (context_.interner.resolve(segments.back()) == "Copy") {
            return true;
        }
    }
    return false;
}

bool CopyOracle::derives_copy(sema::DefId def) const {
    const sema::Def& data = context_.resolved.package.defs[def];
    if (!data.item.valid()) {
        return false;
    }

    const front::Ast& ast = context_.resolved.package.ast(data.unit);
    for (const front::Attr& attr : ast.attrs[ast.items[data.item].attrs]) {
        if (context_.interner.resolve(attr.name) != "derive") {
            continue;
        }

        for (const front::ExprId arg : ast.expr_lists[attr.args]) {
            const auto* name = std::get_if<front::NameExpr>(&ast.exprs[arg].data);
            if (name != nullptr && context_.interner.resolve(name->name) == "Copy") {
                return true;
            }
        }
    }
    return false;
}

}
