#include "types/adt/detached.hpp"

#include <algorithm>
#include <array>
#include <format>
#include <span>
#include <string_view>
#include <utility>

#include "ast/ast.hpp"
#include "types/core/errors.hpp"
#include "types/print/print.hpp"

namespace mosaic::sema {

namespace {

constexpr std::size_t max_detached_depth = 48;
constexpr std::size_t max_detached_frames = 32;

std::optional<DetachedIssue> prefixed(std::string_view label, std::optional<DetachedIssue> issue) {
    if (!issue) {
        return std::nullopt;
    }
    if (issue->path.empty()) {
        issue->path = std::string(label);
    } else {
        issue->path = std::format("{} -> {}", label, issue->path);
    }
    return issue;
}

class DetachedClassifier {
  public:
    DetachedClassifier(
        const Package& package,
        const base::Interner& interner,
        const TypeLowerer& lowerer,
        const Typed& typed,
        const TypeTable& types
    ) : package_(package), interner_(interner), lowerer_(lowerer), typed_(typed), types_(types) {
    }

    [[nodiscard]] std::optional<DetachedIssue> find(TypeRef type) {
        return scan(type, 0, 0);
    }

  private:
    struct Frame {
        const AdtInfo* info = nullptr;
        std::span<const TypeRef> args;
    };

    [[nodiscard]] std::string name(TypeRef type) const {
        return TypePrinter(types_, package_, interner_, nullptr).show(type);
    }

    [[nodiscard]] std::optional<DetachedIssue>
    reject(TypeRef type, std::string_view category) const {
        return DetachedIssue{
            .path = {},
            .reason = std::format("{} `{}`", category, name(type)),
        };
    }

    [[nodiscard]] std::optional<DetachedIssue>
    scan(TypeRef type, std::size_t depth, std::size_t scopes) {
        if (depth >= max_detached_depth) {
            return DetachedIssue{
                .path = {},
                .reason = "type nesting is too deep to prove Detached",
            };
        }
        if (!type.valid()) {
            return std::nullopt;
        }

        const TypeNode node = types_.node(type);
        switch (node.kind) {
        case TypeKind::Error:
        case TypeKind::Never:
        case TypeKind::Void:
        case TypeKind::Bool:
        case TypeKind::Char:
        case TypeKind::Byte:
        case TypeKind::I8:
        case TypeKind::I16:
        case TypeKind::I32:
        case TypeKind::I64:
        case TypeKind::Isize:
        case TypeKind::U8:
        case TypeKind::U16:
        case TypeKind::U32:
        case TypeKind::U64:
        case TypeKind::Usize:
        case TypeKind::F32:
        case TypeKind::F64:
        case TypeKind::CChar:
        case TypeKind::CShort:
        case TypeKind::CInt:
        case TypeKind::CLong:
        case TypeKind::CLongLong:
        case TypeKind::CUChar:
        case TypeKind::CUShort:
        case TypeKind::CUInt:
        case TypeKind::CULong:
        case TypeKind::CULongLong:
        case TypeKind::CFloat:
        case TypeKind::CDouble:
        case TypeKind::CSize:
        case TypeKind::String:
        case TypeKind::SelfParam:
        case TypeKind::Infer:
        case TypeKind::Const:
        case TypeKind::ConstParam:
            return std::nullopt;
        case TypeKind::Ref:
        case TypeKind::RefMut:
            return reject(type, "borrow");
        case TypeKind::Raw:
            return reject(type, "raw pointer");
        case TypeKind::StringView:
        case TypeKind::CStringView:
        case TypeKind::ByteView:
        case TypeKind::Slice:
        case TypeKind::SliceMut:
            return reject(type, "view");
        case TypeKind::Array:
            return prefixed("array element", scan(TypeRef{node.a}, depth + 1, scopes));
        case TypeKind::Distinct:
            return scan(types_.underlying(type), depth + 1, scopes);
        case TypeKind::Fn:
        case TypeKind::FnOnce:
            return scan_fn(node, depth, scopes);
        case TypeKind::Closure:
            return scan_closure(node, depth, scopes);
        case TypeKind::Adt:
            return scan_adt(type, depth, scopes);
        case TypeKind::Param:
            return scan_param(node, depth, scopes);
        }

        return std::nullopt;
    }

    [[nodiscard]] std::optional<DetachedIssue>
    scan_fn(const TypeNode& node, std::size_t depth, std::size_t scopes) {
        const auto params = types_.args_of(node);
        for (std::size_t i = 0; i < params.size(); ++i) {
            auto issue =
                prefixed(std::format("parameter {}", i), scan(params[i], depth + 1, scopes));
            if (issue) {
                return issue;
            }
        }
        return prefixed("return type", scan(TypeRef{node.a}, depth + 1, scopes));
    }

    [[nodiscard]] std::optional<DetachedIssue>
    scan_closure(const TypeNode& node, std::size_t depth, std::size_t scopes) {
        const ClosureInfo& info = typed_.closures.info(node.a);
        const auto captures = typed_.closures.captures_of(info);

        if (!info.is_move) {
            if (captures.empty()) {
                return std::nullopt;
            }
            const Capture& capture = captures.front();
            return prefixed(
                std::format("capture '{}'", interner_.resolve(capture.name)),
                reject(capture.type, "borrow")
            );
        }

        for (std::size_t i = 0; i < captures.size(); ++i) {
            const Capture& capture = captures[i];
            auto issue = prefixed(
                std::format("capture '{}'", interner_.resolve(capture.name)),
                scan(capture.type, depth + 1, scopes)
            );
            if (issue) {
                return issue;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] std::optional<DetachedIssue>
    scan_param(const TypeNode& node, std::size_t depth, std::size_t scopes) {
        if (node.b != builtin_unit) {
            for (std::size_t i = scopes; i > 0; --i) {
                const Frame& frame = frames_[i - 1];
                const AdtInfo& info = *frame.info;
                if (node.b != info.unit || node.a < info.param_base) {
                    continue;
                }
                const std::size_t index = node.a - info.param_base;
                if (index >= frame.args.size()) {
                    continue;
                }
                return scan(frame.args[index], depth + 1, i - 1);
            }

            if (node.b < package_.units.size()) {
                const front::Ast& ast = package_.ast(node.b);
                if (node.a < ast.generic_params.size()) {
                    const front::List<front::GenericParam> one{.start = node.a, .count = 1};
                    const front::GenericParam& generic = ast.generic_params[one][0];
                    for (const front::TypeId bound : ast.type_lists[generic.bounds]) {
                        const DefId interface = lowerer_.bound_def(node.b, bound);
                        if (interface.valid() &&
                            typed_.prelude.interface_of(interface) == InterfaceClass::Detached) {
                            return std::nullopt;
                        }
                    }
                    return DetachedIssue{
                        .path = {},
                        .reason = std::format(
                            "unbounded type parameter `{}`",
                            interner_.resolve(generic.name)
                        ),
                    };
                }
            }
        }

        return DetachedIssue{
            .path = {},
            .reason = "unbounded type parameter",
        };
    }

    [[nodiscard]] std::string field_label(const Payload& payload, std::size_t index) const {
        if (payload.name_span.length() > 0) {
            return std::format("field '{}'", interner_.resolve(payload.name));
        }
        return std::format("field {}", index);
    }

    struct ContainerCheck {
        bool handled = false;
        std::optional<DetachedIssue> issue;
    };

    [[nodiscard]] ContainerCheck scan_owned_container(
        const Def& def,
        std::span<const TypeRef> args,
        std::size_t depth,
        std::size_t scopes
    ) {
        if (def.unit >= package_.units.size()) {
            return {};
        }

        const ModuleId module = package_.unit_modules[def.unit];
        const std::string_view path = interner_.resolve(package_.modules[module].path);
        const std::string_view def_name = interner_.resolve(def.name);
        const auto check = [&](std::string_view label,
                               std::size_t index) -> std::optional<DetachedIssue> {
            if (index >= args.size()) {
                return std::nullopt;
            }
            return prefixed(label, scan(args[index], depth + 1, scopes));
        };

        if (path == "std.alloc.vec" && def_name == "Vec") {
            if (auto issue = check("element type", 0)) {
                return {.handled = true, .issue = std::move(issue)};
            }
            return {.handled = true, .issue = check("allocator", 1)};
        }
        if (path == "std.alloc.map" && def_name == "Map") {
            if (auto issue = check("key type", 0)) {
                return {.handled = true, .issue = std::move(issue)};
            }
            if (auto issue = check("value type", 1)) {
                return {.handled = true, .issue = std::move(issue)};
            }
            return {.handled = true, .issue = check("allocator", 2)};
        }
        if (path == "std.alloc.string" && def_name == "String") {
            return {.handled = true, .issue = check("allocator", 0)};
        }
        return {};
    }

    [[nodiscard]] std::optional<DetachedIssue>
    scan_adt(TypeRef type, std::size_t depth, std::size_t scopes) {
        const DefId def = types_.adt_def(type);
        const auto args = types_.args(type);

        if (typed_.prelude.is_structural_wrapper(def)) {
            const bool tuple = typed_.prelude.is_tuple(def);
            for (std::size_t i = 0; i < args.size(); ++i) {
                auto issue = prefixed(
                    tuple ? std::format("element {}", i) : std::format("type argument {}", i),
                    scan(args[i], depth + 1, scopes)
                );
                if (issue) {
                    return issue;
                }
            }
            return std::nullopt;
        }

        const AdtInfo* info = typed_.adts.find(def);
        if (info == nullptr) {
            return std::nullopt;
        }
        if (info->is_confined) {
            return DetachedIssue{
                .path = {},
                .reason = std::format("confined type `{}`", name(type)),
            };
        }

        const ContainerCheck container =
            scan_owned_container(package_.defs[def], args, depth, scopes);
        if (container.handled) {
            return container.issue;
        }

        for (std::size_t i = 0; i < scopes; ++i) {
            if (frames_[i].info == info && std::ranges::equal(frames_[i].args, args)) {
                return std::nullopt;
            }
        }
        if (scopes >= max_detached_frames) {
            return DetachedIssue{
                .path = {},
                .reason = "generic type nesting is too deep to prove Detached",
            };
        }

        frames_[scopes] = Frame{.info = info, .args = args};
        const std::size_t inner_scopes = scopes + 1;

        if (!info->is_enum) {
            const auto fields = typed_.adts.fields(*info);
            for (std::size_t i = 0; i < fields.size(); ++i) {
                auto issue = prefixed(
                    field_label(fields[i], i),
                    scan(fields[i].type, depth + 1, inner_scopes)
                );
                if (issue) {
                    return issue;
                }
            }
            return std::nullopt;
        }

        for (const VariantInfo& variant : typed_.adts.variants_of(*info)) {
            const auto payloads = typed_.adts.payload(variant);
            for (std::size_t i = 0; i < payloads.size(); ++i) {
                const Payload& payload = payloads[i];
                std::string label;
                if (payload.name_span.length() > 0) {
                    label = std::format(
                        "variant '{}' field '{}'",
                        interner_.resolve(variant.name),
                        interner_.resolve(payload.name)
                    );
                } else {
                    label =
                        std::format("variant '{}' payload {}", interner_.resolve(variant.name), i);
                }
                auto issue = prefixed(label, scan(payload.type, depth + 1, inner_scopes));
                if (issue) {
                    return issue;
                }
            }
        }
        return std::nullopt;
    }

    const Package& package_;
    const base::Interner& interner_;
    const TypeLowerer& lowerer_;
    const Typed& typed_;
    const TypeTable& types_;
    std::array<Frame, max_detached_frames> frames_{};
};

}

void apply_confined_attribute(
    const Package& package,
    const base::Interner& interner,
    base::Diagnostics& diagnostics,
    const Def& def,
    AdtInfo* info
) {
    const front::Ast& ast = package.ast(def.unit);
    const base::FileId file = package.units[def.unit].file;
    const front::Item& item = ast.items[def.item];

    for (const front::Attr& attr : ast.attrs[item.attrs]) {
        if (!front::unqualified_attr(ast, attr) || interner.resolve(attr.name) != "confined") {
            continue;
        }
        if (!ast.expr_lists[attr.args].empty()) {
            diagnostics
                .error(type_error::attribute, file, attr.span, "`@confined` takes no arguments");
            continue;
        }
        if (info != nullptr) {
            info->is_confined = true;
        }
    }
}

std::optional<DetachedIssue> not_detached_reason(
    const Package& package,
    const base::Interner& interner,
    const TypeLowerer& lowerer,
    const Typed& typed,
    const TypeTable& types,
    TypeRef type
) {
    return DetachedClassifier(package, interner, lowerer, typed, types).find(type);
}

bool is_detached_type(
    const Package& package,
    const base::Interner& interner,
    const TypeLowerer& lowerer,
    const Typed& typed,
    const TypeTable& types,
    TypeRef type
) {
    return !not_detached_reason(package, interner, lowerer, typed, types, type).has_value();
}

}
