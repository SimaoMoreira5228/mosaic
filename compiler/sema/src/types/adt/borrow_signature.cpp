#include "types/adt/borrow_signature.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <span>
#include <string>

#include "types/adt/view_shape.hpp"
#include "types/core/errors.hpp"
#include "types/lower/lower.hpp"

namespace mosaic::sema {

namespace {

constexpr std::size_t max_borrow_depth = 8;
constexpr std::size_t max_view_depth = 16;

class ViewShapeWalker {
  public:
    ViewShapeWalker(const Typed& typed, const TypeTable& types) : typed_(typed), types_(types) {
    }

    [[nodiscard]] ViewShape shape(TypeRef type) {
        depth_ = 0;
        return classify(type, 0);
    }

  private:
    struct Frame {
        const AdtInfo* info = nullptr;
        std::span<const TypeRef> args;
    };

    static ViewShape combine(ViewShape left, ViewShape right) {
        if (left == ViewShape::Multiple || right == ViewShape::Multiple ||
            (left == ViewShape::Single && right == ViewShape::Single)) {
            return ViewShape::Multiple;
        }
        if (left == ViewShape::Single || right == ViewShape::Single) {
            return ViewShape::Single;
        }
        return ViewShape::None;
    }

    [[nodiscard]] ViewShape classify(TypeRef type, std::size_t depth) {
        if (depth >= max_view_depth) {
            return ViewShape::Multiple;
        }

        switch (types_.kind(type)) {
        case TypeKind::Ref:
        case TypeKind::RefMut:
        case TypeKind::Slice:
        case TypeKind::SliceMut:
        case TypeKind::StringView:
        case TypeKind::CStringView:
        case TypeKind::ByteView:
            return ViewShape::Single;
        case TypeKind::Closure:
        case TypeKind::SelfParam:
        case TypeKind::Infer:
            return ViewShape::Multiple;
        case TypeKind::Array: {
            const ViewShape element = classify(types_.element(type), depth + 1);
            return element == ViewShape::None ? ViewShape::None : ViewShape::Multiple;
        }
        case TypeKind::Distinct:
            return classify(types_.underlying(type), depth + 1);
        case TypeKind::Param:
            return classify_param(type, depth);
        case TypeKind::Adt:
            return classify_adt(type, depth);
        default:
            return ViewShape::None;
        }
    }

    [[nodiscard]] ViewShape classify_param(TypeRef type, std::size_t depth) {
        const TypeNode node = types_.node(type);
        for (std::size_t i = depth_; i > 0; --i) {
            const Frame& frame = frames_[i - 1];
            const AdtInfo& info = *frame.info;
            if (node.b != info.unit || node.a < info.param_base ||
                node.a - info.param_base >= frame.args.size()) {
                continue;
            }
            return classify(frame.args[node.a - info.param_base], depth + 1);
        }
        return ViewShape::Multiple;
    }

    [[nodiscard]] ViewShape classify_adt(TypeRef type, std::size_t depth) {
        const DefId def = types_.adt_def(type);
        const std::span<const TypeRef> args = types_.args(type);
        if (typed_.prelude.is_structural_wrapper(def)) {
            ViewShape shape = ViewShape::None;
            for (const TypeRef arg : args) {
                shape = combine(shape, classify(arg, depth + 1));
            }
            return shape;
        }

        const AdtInfo* info = typed_.adts.find(def);
        if (info == nullptr || info->is_union || depth_ >= max_view_depth) {
            return ViewShape::Multiple;
        }

        frames_[depth_++] = Frame{.info = info, .args = args};
        ViewShape shape = ViewShape::None;
        const auto add = [&](std::span<const Payload> payloads) {
            for (const Payload& payload : payloads) {
                shape = combine(shape, classify(payload.type, depth + 1));
            }
        };

        if (!info->is_enum) {
            add(typed_.adts.fields(*info));
        } else {
            for (const VariantInfo& variant : typed_.adts.variants_of(*info)) {
                add(typed_.adts.payload(variant));
            }
        }
        --depth_;
        return shape;
    }

    const Typed& typed_;
    const TypeTable& types_;
    std::array<Frame, max_view_depth> frames_{};
    std::size_t depth_ = 0;
};

class BorrowClassifier {
  public:
    BorrowClassifier(const Typed& typed, const TypeTable& types) : typed_(typed), types_(types) {
    }

    [[nodiscard]] bool is_view(TypeRef type, std::size_t depth) const {
        if (depth >= max_borrow_depth) {
            return false;
        }

        switch (types_.kind(type)) {
        case TypeKind::Ref:
        case TypeKind::RefMut:
        case TypeKind::Slice:
        case TypeKind::SliceMut:
        case TypeKind::StringView:
        case TypeKind::CStringView:
        case TypeKind::ByteView:
            return true;
        case TypeKind::Adt: {
            const DefId def = types_.adt_def(type);
            const bool wrapper = typed_.prelude.is_structural_wrapper(def);
            return wrapper && std::ranges::any_of(types_.args(type), [&](TypeRef arg) {
                       return is_view(arg, depth + 1);
                   });
        }
        default:
            return false;
        }
    }

    [[nodiscard]] bool carries_borrow(TypeRef type, std::size_t depth) const {
        if (depth >= max_borrow_depth) {
            return false;
        }

        switch (types_.kind(type)) {
        case TypeKind::Ref:
        case TypeKind::RefMut:
        case TypeKind::Slice:
        case TypeKind::SliceMut:
        case TypeKind::StringView:
        case TypeKind::CStringView:
        case TypeKind::ByteView:
            return true;
        case TypeKind::Array:
            return carries_borrow(types_.element(type), depth + 1);
        case TypeKind::Distinct:
            return carries_borrow(types_.underlying(type), depth + 1);
        case TypeKind::Adt:
            return adt_carries_borrow(type, depth);
        default:
            return false;
        }
    }

  private:
    [[nodiscard]] bool adt_carries_borrow(TypeRef type, std::size_t depth) const {
        const bool in_arguments = std::ranges::any_of(types_.args(type), [&](TypeRef arg) {
            return carries_borrow(arg, depth + 1);
        });
        if (in_arguments) {
            return true;
        }

        const AdtInfo* info = typed_.adts.find(types_.adt_def(type));
        if (info == nullptr) {
            return false;
        }

        const auto any_payload = [&](std::span<const Payload> payloads) {
            return std::ranges::any_of(payloads, [&](const Payload& payload) {
                return carries_borrow(payload.type, depth + 1);
            });
        };

        if (!info->is_enum) {
            return any_payload(typed_.adts.fields(*info));
        }

        return std::ranges::any_of(typed_.adts.variants_of(*info), [&](const VariantInfo& variant) {
            return any_payload(typed_.adts.payload(variant));
        });
    }

    const Typed& typed_;
    const TypeTable& types_;
};

std::string candidate_list(const std::vector<std::string_view>& names) {
    std::string text;
    for (const std::string_view name : names) {
        text += text.empty() ? "`" : ", `";
        text += name;
        text += "`";
    }
    return text;
}

}

ViewShape view_shape(const Typed& typed, const TypeTable& types, TypeRef type) {
    ViewShapeWalker walker(typed, types);
    return walker.shape(type);
}

void validate_borrow_signatures(
    const Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const Typed& typed
) {
    const BorrowClassifier classifier(typed, typed.types);

    for (std::uint32_t id = 0; id < package.defs.size(); ++id) {
        const Def& def = package.defs[DefId{id}];
        const FnSig* sig = typed.sigs.fn(DefId{id});
        if (sig == nullptr || !def.item.valid() || sig->receiver != front::Receiver::None ||
            !sig->has_body) {
            continue;
        }

        if (!classifier.is_view(typed.types.ret(sig->type), 0)) {
            continue;
        }

        const auto& ast = package.ast(def.unit);
        const auto& item = std::get<front::FnItem>(ast.items[def.item].data);
        const auto params = ast.params[item.params];
        const auto types = typed.types.args(sig->type);

        std::vector<std::string_view> candidates;
        for (std::size_t i = 0; i < params.size() && i < types.size(); ++i) {
            if (classifier.carries_borrow(types[i], 0)) {
                candidates.push_back(interner.resolve(params[i].name));
            }
        }

        if (candidates.size() < 2) {
            continue;
        }

        diagnostics.error(
            type_error::ambiguous_borrow,
            package.units[def.unit].file,
            item.name_span,
            std::format(
                "the returned view could borrow from any of {}; a function without `self` "
                "may return a view of exactly one borrowed parameter, so pass one of them "
                "by value, return a handle, or restructure",
                candidate_list(candidates)
            )
        );
    }
}

namespace {

class ReferenceViewWalker {
  public:
    ReferenceViewWalker(const Typed& typed, const TypeTable& types) : typed_(typed), types_(types) {
    }

    [[nodiscard]] bool contains(TypeRef type) {
        depth_ = 0;
        return scan(type, 0);
    }

  private:
    struct Frame {
        const AdtInfo* info = nullptr;
        std::span<const TypeRef> args;
    };

    [[nodiscard]] bool scan_param(TypeRef type, std::size_t depth) {
        const TypeNode node = types_.node(type);
        for (std::size_t i = depth_; i > 0; --i) {
            const Frame& frame = frames_[i - 1];
            const AdtInfo& info = *frame.info;
            if (node.b != info.unit || node.a < info.param_base ||
                node.a - info.param_base >= frame.args.size()) {
                continue;
            }
            return scan(frame.args[node.a - info.param_base], depth + 1);
        }
        return true;
    }

    [[nodiscard]] bool scan(TypeRef type, std::size_t depth) {
        if (depth >= max_view_depth) {
            return true;
        }

        switch (types_.kind(type)) {
        case TypeKind::Ref:
        case TypeKind::RefMut:
        case TypeKind::Raw:
        case TypeKind::Closure:
        case TypeKind::SelfParam:
        case TypeKind::Infer:
        case TypeKind::Error:
            return true;
        case TypeKind::Param:
            return scan_param(type, depth);
        case TypeKind::Distinct:
            return scan(types_.underlying(type), depth + 1);
        case TypeKind::Array:
            return scan(types_.element(type), depth + 1);
        case TypeKind::Adt: {
            const DefId def = types_.adt_def(type);
            const std::span<const TypeRef> args = types_.args(type);
            for (const TypeRef arg : args) {
                if (scan(arg, depth + 1)) {
                    return true;
                }
            }
            if (typed_.prelude.is_structural_wrapper(def)) {
                return false;
            }
            const AdtInfo* info = typed_.adts.find(def);
            if (info == nullptr || info->is_union || depth_ >= max_view_depth) {
                return true;
            }
            frames_[depth_++] = Frame{.info = info, .args = args};
            const auto any_payload = [&](std::span<const Payload> payloads) {
                return std::ranges::any_of(payloads, [&](const Payload& payload) {
                    return scan(payload.type, depth + 1);
                });
            };
            bool found = false;
            if (!info->is_enum) {
                found = any_payload(typed_.adts.fields(*info));
            } else {
                found = std::ranges::any_of(
                    typed_.adts.variants_of(*info),
                    [&](const VariantInfo& variant) {
                        return any_payload(typed_.adts.payload(variant));
                    }
                );
            }
            --depth_;
            return found;
        }
        default:
            return false;
        }
    }

    const Typed& typed_;
    const TypeTable& types_;
    std::array<Frame, max_view_depth> frames_{};
    std::size_t depth_ = 0;
};

bool interface_view_return(
    const Package& package,
    const TypeLowerer& lowerer,
    const Typed& typed,
    DefId interface,
    std::size_t depth
);

bool bound_view_return(
    const Package& package,
    const TypeLowerer& lowerer,
    const Typed& typed,
    std::uint32_t unit,
    front::TypeId bound,
    std::size_t depth
) {
    if (depth >= max_view_depth) {
        return true;
    }

    const DefId interface = lowerer.bound_def(unit, bound);
    if (!interface.valid()) {
        return false;
    }

    if (interface == typed.prelude.fn_interface || interface == typed.prelude.fn_once_interface) {
        const TypeRef type = typed.units[unit].ast_types[bound.value];
        if (!type.valid() || !has_args(typed.types.kind(type))) {
            return true;
        }
        return view_shape(typed, typed.types, typed.types.ret(type)) != ViewShape::None;
    }

    return interface_view_return(package, lowerer, typed, interface, depth + 1);
}

bool interface_view_return(
    const Package& package,
    const TypeLowerer& lowerer,
    const Typed& typed,
    DefId interface,
    std::size_t depth
) {
    if (depth >= max_view_depth || !interface.valid()) {
        return true;
    }

    const Def& def = package.defs[interface];
    if (def.kind == DefKind::Builtin) {
        return false;
    }
    if (def.kind != DefKind::Interface) {
        return true;
    }

    const front::Ast& owner = package.ast(def.unit);
    const auto& decl = std::get<front::InterfaceItem>(owner.items[def.item].data);
    for (const front::TypeId parent : owner.type_lists[decl.bounds]) {
        if (bound_view_return(package, lowerer, typed, def.unit, parent, depth + 1)) {
            return true;
        }
    }

    std::vector<base::Symbol> names;
    package.members.names_of(interface, names);
    for (const base::Symbol name : names) {
        const DefId member = package.members.find(interface, name);
        const FnSig* sig = typed.sigs.fn(member);
        if (sig == nullptr || sig->receiver == front::Receiver::None) {
            continue;
        }
        const TypeRef ret = typed.types.ret(sig->type);
        if (view_shape(typed, typed.types, ret) != ViewShape::None) {
            return true;
        }
    }
    return false;
}

}

bool view_contains_reference(const Typed& typed, const TypeTable& types, TypeRef type) {
    return ReferenceViewWalker(typed, types).contains(type);
}

void mark_generic_view_bounds(const Package& package, const TypeLowerer& lowerer, Typed& typed) {
    for (std::uint32_t unit = 0; unit < package.units.size(); ++unit) {
        const front::Ast& ast = package.ast(unit);
        for (std::size_t index = 0; index < ast.generic_params.size(); ++index) {
            const front::List<front::GenericParam> one{
                .start = static_cast<std::uint32_t>(index),
                .count = 1
            };
            bool exposes = false;
            for (const front::TypeId bound : ast.type_lists[ast.generic_params[one][0].bounds]) {
                exposes = exposes || bound_view_return(package, lowerer, typed, unit, bound, 0);
            }
            typed.units[unit].view_bounds[index] = exposes ? 1 : 0;
        }
    }
}

}
