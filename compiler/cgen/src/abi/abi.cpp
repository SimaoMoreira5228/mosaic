#include "abi/abi.hpp"

#include <algorithm>
#include <string_view>
#include <utility>

namespace mosaic::cgen {

namespace {

bool scalar_kind(sema::TypeKind kind) {
    return sema::is_integer(kind) || sema::is_float(kind) || kind == sema::TypeKind::Bool ||
        kind == sema::TypeKind::Char;
}

std::string pointer_name(std::string_view inner) {
    return std::string(inner) + "*";
}

}

std::uint32_t Abi::variant_index(sema::DefId def, std::string_view name) const {
    const sema::AdtInfo* info = env_.typed.adts.find(def);
    if (info == nullptr) {
        return name == "None" || name == "Err" ? 1 : 0;
    }

    const std::span<const sema::VariantInfo> variants = env_.typed.adts.variants_of(*info);
    for (std::uint32_t index = 0; index < variants.size(); ++index) {
        if (env_.interner.resolve(variants[index].name) == name) {
            return index;
        }
    }
    return name == "None" || name == "Err" ? 1 : 0;
}

std::uint32_t Abi::option_variant(std::string_view name) const {
    return variant_index(env_.typed.prelude.option, name);
}

std::uint32_t Abi::result_variant(std::string_view name) const {
    return variant_index(env_.typed.prelude.result, name);
}

const OptionInfo* Abi::option_info(RType type) const {
    const auto found = std::ranges::find_if(options_, [&](const OptionInfo& info) {
        return info.type == type;
    });
    return found == options_.end() ? nullptr : &*found;
}

const ResultInfo* Abi::result_info(RType type) const {
    const auto found = std::ranges::find_if(results_, [&](const ResultInfo& info) {
        return info.type == type;
    });
    return found == results_.end() ? nullptr : &*found;
}

const EnumValueInfo* Abi::enum_value_info(RType type) const {
    const auto found = std::ranges::find_if(enum_values_, [&](const EnumValueInfo& info) {
        return info.type == type;
    });
    return found == enum_values_.end() ? nullptr : &*found;
}

std::string Abi::container_component(std::string_view name) const {
    constexpr std::string_view prefix = "mosaic_";
    if (name.starts_with(prefix)) {
        name.remove_prefix(prefix.size());
    }

    std::string text;
    for (const char byte : name) {
        const bool word = (byte >= '0' && byte <= '9') || (byte >= 'a' && byte <= 'z') ||
            (byte >= 'A' && byte <= 'Z') || byte == '_';
        text += word ? byte : '_';
    }
    return text.empty() ? "unnamed" : text;
}

std::string Abi::slice_name(RType element) {
    std::string text = "mosaic_slice_";
    for (const char byte : ctypes_.name(element)) {
        const bool word = (byte >= '0' && byte <= '9') || (byte >= 'a' && byte <= 'z') ||
            (byte >= 'A' && byte <= 'Z') || byte == '_';
        text += word ? byte : '_';
    }
    return text;
}

std::string Abi::struct_name(sema::DefId def) {
    if (struct_names_.size() < env_.package.defs.size()) {
        struct_names_.resize(env_.package.defs.size());
    }
    if (!struct_names_[def.value].empty()) {
        return struct_names_[def.value];
    }

    const std::string_view name = env_.interner.resolve(env_.package.defs[def].name);
    std::string base = "mosaic_";
    for (const char byte : name) {
        const bool word = (byte >= '0' && byte <= '9') || (byte >= 'a' && byte <= 'z') ||
            (byte >= 'A' && byte <= 'Z') || byte == '_';
        base += word ? byte : '_';
    }

    std::size_t same_name = 0;
    for (std::uint32_t index = 0; index < env_.package.defs.size(); ++index) {
        const sema::Def& other = env_.package.defs[sema::DefId{index}];
        if (other.kind == sema::DefKind::Struct && env_.interner.resolve(other.name) == name) {
            ++same_name;
        }
    }

    std::string candidate = same_name > 1 ? base + "_" + std::to_string(def.value) : base;

    for (std::uint32_t index = 0; index < struct_names_.size(); ++index) {
        if (index != def.value && struct_names_[index] == candidate) {
            candidate += "_" + std::to_string(def.value);
            break;
        }
    }

    struct_names_[def.value] = candidate;
    return candidate;
}

std::string Abi::enum_name(sema::DefId def) {
    if (enum_names_.size() < env_.package.defs.size()) {
        enum_names_.resize(env_.package.defs.size());
    }
    if (!enum_names_[def.value].empty()) {
        return enum_names_[def.value];
    }

    const std::string_view name = env_.interner.resolve(env_.package.defs[def].name);
    const std::string base = "mosaic_enum_" + container_component(name);

    std::size_t same_name = 0;
    for (std::uint32_t index = 0; index < env_.package.defs.size(); ++index) {
        const sema::Def& other = env_.package.defs[sema::DefId{index}];
        if (other.kind == sema::DefKind::Enum && env_.interner.resolve(other.name) == name) {
            ++same_name;
        }
    }

    std::string candidate = same_name > 1 ? base + "_" + std::to_string(def.value) : base;

    for (std::uint32_t index = 0; index < enum_names_.size(); ++index) {
        if (index != def.value && enum_names_[index] == candidate) {
            candidate += "_" + std::to_string(def.value);
            break;
        }
    }

    enum_names_[def.value] = candidate;
    return candidate;
}

bool Abi::field_type(RType type, std::string& base, std::string& suffix, std::size_t depth) {
    if (depth > 64) {
        return false;
    }

    if (types_.kind(type) == sema::TypeKind::Array) {
        std::string inner_suffix;
        if (!field_type(types_.inner(type), base, inner_suffix, depth + 1)) {
            return false;
        }
        suffix = "[" + std::to_string(types_.array_length(type)) + "]" + inner_suffix;
        return true;
    }

    const std::optional<AbiType> lowered = lower(type);
    if (!lowered) {
        return false;
    }

    switch (lowered->kind) {
    case AbiKind::Scalar:
    case AbiKind::Pointer:
    case AbiKind::Struct:
        base = lowered->name;
        suffix.clear();
        return true;
    default:
        return false;
    }
}

std::optional<AbiType> Abi::lower_struct(RType type) {
    const sema::DefId def{types_.node(type).a};
    const sema::AdtInfo* info = env_.typed.adts.find(def);
    if (info == nullptr || info->is_enum || !info->repr_c || !types_.words(type).empty()) {
        return std::nullopt;
    }

    if (struct_state_.size() < env_.package.defs.size()) {
        struct_state_.resize(env_.package.defs.size(), 0);
    }
    if (struct_state_[def.value] == 1) {
        return std::nullopt;
    }

    const std::string name = struct_name(def);
    if (struct_state_[def.value] == 2) {
        return AbiType{
            .kind = AbiKind::Struct,
            .name = name,
            .type = type,
            .inner = {},
        };
    }

    struct_state_[def.value] = 1;

    const interp::Layout layout = layouts_.of(type);
    if (!layout.ok()) {
        struct_state_[def.value] = 0;
        return std::nullopt;
    }

    StructInfo result{
        .type = type,
        .name = name,
        .fields = {},
        .attribute = ctypes_.record_attribute(type),
        .align_prefix = ctypes_.align_prefix(type),
        .size = layout.size,
        .align = layout.align,
    };
    const std::span<const sema::Payload> fields = env_.typed.adts.fields(*info);
    if (fields.empty()) {
        struct_state_[def.value] = 0;
        return std::nullopt;
    }

    for (const sema::Payload& field : fields) {
        const RType field_rtype =
            types_.convert(env_.typed.types, field.type, std::span<const interp::SubstEntry>());
        if (!field_rtype.valid()) {
            struct_state_[def.value] = 0;
            return std::nullopt;
        }

        std::string base;
        std::string suffix;
        if (!field_type(field_rtype, base, suffix, 0)) {
            struct_state_[def.value] = 0;
            return std::nullopt;
        }

        const std::string field_name(env_.interner.resolve(field.name));
        std::string declaration = base;
        declaration += ' ';
        declaration += field_name;
        declaration += suffix;

        result.fields.push_back(
            StructField{
                .name = field_name,
                .declaration = std::move(declaration),
            }
        );
    }

    structs_.push_back(std::move(result));
    struct_state_[def.value] = 2;

    return AbiType{
        .kind = AbiKind::Struct,
        .name = name,
        .type = type,
        .inner = {},
    };
}

std::optional<PayloadInfo> Abi::lower_payload(RType type) {
    const std::optional<AbiType> lowered = lower(type);
    if (!lowered || (lowered->kind != AbiKind::Scalar && lowered->kind != AbiKind::Struct)) {
        return std::nullopt;
    }
    return PayloadInfo{
        .type = type,
        .kind = lowered->kind,
        .name = lowered->name,
    };
}

std::optional<PayloadInfo> Abi::lower_enum_payload(RType type) {
    const std::optional<AbiType> lowered = lower(type);
    if (!lowered) {
        return std::nullopt;
    }

    switch (lowered->kind) {
    case AbiKind::Scalar:
    case AbiKind::Pointer:
    case AbiKind::Struct:
        return PayloadInfo{
            .type = type,
            .kind = lowered->kind,
            .name = lowered->name,
        };
    default:
        return std::nullopt;
    }
}

std::optional<AbiType> Abi::lower_enum_value(RType type, sema::DefId def) {
    const auto known = std::ranges::find_if(enum_values_, [&](const EnumValueInfo& info) {
        return info.type == type;
    });
    if (known != enum_values_.end()) {
        return AbiType{
            .kind = AbiKind::EnumValue,
            .name = known->name,
            .type = type,
            .inner = {},
        };
    }

    if (enum_state_.size() < env_.package.defs.size()) {
        enum_state_.resize(env_.package.defs.size(), 0);
    }

    const std::string name = enum_name(def);
    if (enum_state_[def.value] == 2) {
        return AbiType{
            .kind = AbiKind::EnumValue,
            .name = name,
            .type = type,
            .inner = {},
        };
    }
    if (enum_state_[def.value] == 1) {
        return std::nullopt;
    }

    const interp::Layout layout = layouts_.of(type);
    if (!layout.ok() || !layout.is_enum) {
        return std::nullopt;
    }

    enum_state_[def.value] = 1;

    const sema::AdtInfo* info = env_.typed.adts.find(def);
    if (info == nullptr) {
        enum_state_[def.value] = 0;
        return std::nullopt;
    }

    EnumValueInfo result{
        .type = type,
        .name = name,
        .tag_name = std::string(ctypes_.tag_name(info->tag)),
        .arms = {},
    };
    for (std::uint32_t variant = 0; variant < layout.variants; ++variant) {
        const std::uint32_t count = layouts_.field_count(layout, variant);
        if (count == 0) {
            continue;
        }

        EnumArm arm{.variant = variant, .fields = {}};
        arm.fields.reserve(count);
        for (std::uint32_t index = 0; index < count; ++index) {
            const std::optional<PayloadInfo> field =
                lower_enum_payload(layouts_.field(layout, variant, index).type);
            if (!field) {
                enum_state_[def.value] = 0;
                return std::nullopt;
            }
            arm.fields.push_back(*field);
        }
        result.arms.push_back(std::move(arm));
    }

    enum_values_.push_back(std::move(result));
    enum_state_[def.value] = 2;

    return AbiType{
        .kind = AbiKind::EnumValue,
        .name = name,
        .type = type,
        .inner = {},
    };
}

std::optional<AbiType> Abi::lower_option(RType type, RType payload_type) {
    const auto known = std::ranges::find_if(options_, [&](const OptionInfo& info) {
        return info.type == type;
    });
    if (known != options_.end()) {
        return AbiType{
            .kind = AbiKind::OptionValue,
            .name = known->name,
            .type = type,
            .inner = payload_type,
        };
    }

    const std::optional<PayloadInfo> payload = lower_payload(payload_type);
    if (!payload) {
        return std::nullopt;
    }

    std::string name = "mosaic_option_";
    name += container_component(payload->name);

    options_.push_back(
        OptionInfo{
            .type = type,
            .name = name,
            .payload = *payload,
        }
    );
    return AbiType{
        .kind = AbiKind::OptionValue,
        .name = std::move(name),
        .type = type,
        .inner = payload_type,
    };
}

std::optional<AbiType> Abi::lower_result(RType type, RType ok_type, RType err_type) {
    const auto known = std::ranges::find_if(results_, [&](const ResultInfo& info) {
        return info.type == type;
    });
    if (known != results_.end()) {
        return AbiType{
            .kind = AbiKind::ResultValue,
            .name = known->name,
            .type = type,
            .inner = {},
        };
    }

    const std::optional<PayloadInfo> ok = lower_payload(ok_type);
    const std::optional<PayloadInfo> err = lower_payload(err_type);
    if (!ok || !err) {
        return std::nullopt;
    }

    std::string name = "mosaic_result_";
    name += container_component(ok->name);
    name += '_';
    name += container_component(err->name);

    results_.push_back(
        ResultInfo{
            .type = type,
            .name = name,
            .ok = *ok,
            .err = *err,
        }
    );
    return AbiType{
        .kind = AbiKind::ResultValue,
        .name = std::move(name),
        .type = type,
        .inner = {},
    };
}

std::optional<AbiType> Abi::lower_pointee(RType type) {
    const sema::TypeKind kind = types_.kind(type);
    if (kind == sema::TypeKind::Void || kind == sema::TypeKind::Never) {
        return AbiType{.kind = AbiKind::Void, .name = "void", .type = type, .inner = {}};
    }

    std::optional<AbiType> lowered = lower(type);
    if (!lowered) {
        return std::nullopt;
    }
    if (lowered->kind == AbiKind::CString || lowered->kind == AbiKind::OptionRef ||
        lowered->kind == AbiKind::OptionValue || lowered->kind == AbiKind::ResultValue ||
        lowered->kind == AbiKind::StringView || lowered->kind == AbiKind::ByteView ||
        lowered->kind == AbiKind::Void) {
        return std::nullopt;
    }
    return lowered;
}

std::optional<AbiType> Abi::lower(RType type) {
    if (!type.valid()) {
        return std::nullopt;
    }

    const sema::TypeKind kind = types_.kind(type);

    switch (kind) {
    case sema::TypeKind::Void:
    case sema::TypeKind::Never:
        return AbiType{.kind = AbiKind::Void, .name = "void", .type = type, .inner = {}};
    case sema::TypeKind::StringView:
        string_view_ = true;
        return AbiType{
            .kind = AbiKind::StringView,
            .name = "mosaic_string_view",
            .type = type,
            .inner = {},
        };
    case sema::TypeKind::ByteView:
        byte_view_ = true;
        return AbiType{
            .kind = AbiKind::ByteView,
            .name = "mosaic_byte_view",
            .type = type,
            .inner = {},
        };
    case sema::TypeKind::CStringView:
        return AbiType{.kind = AbiKind::CString, .name = "const char*", .type = type, .inner = {}};
    case sema::TypeKind::Slice:
    case sema::TypeKind::SliceMut: {
        const RType element = types_.inner(type);
        if (!scalar_kind(types_.kind(element))) {
            return std::nullopt;
        }

        const auto known = std::ranges::find_if(slices_, [&](const SliceInfo& info) {
            return info.element == element;
        });
        if (known != slices_.end()) {
            return AbiType{
                .kind = AbiKind::Slice,
                .name = known->name,
                .type = type,
                .inner = element,
            };
        }

        SliceInfo info{
            .type = type,
            .element = element,
            .name = slice_name(element),
        };
        slices_.push_back(info);
        return AbiType{
            .kind = AbiKind::Slice,
            .name = std::move(info.name),
            .type = type,
            .inner = element,
        };
    }
    case sema::TypeKind::Ref:
    case sema::TypeKind::RefMut:
    case sema::TypeKind::Raw: {
        const RType inner = types_.inner(type);
        const std::optional<AbiType> pointee = lower_pointee(inner);
        if (!pointee) {
            return std::nullopt;
        }
        return AbiType{
            .kind = AbiKind::Pointer,
            .name = pointer_name(pointee->name),
            .type = type,
            .inner = inner,
        };
    }
    case sema::TypeKind::Adt: {
        const sema::DefId def{types_.node(type).a};
        const std::span<const std::uint32_t> args = types_.words(type);

        if (def == env_.typed.prelude.option) {
            if (args.size() != 1) {
                return std::nullopt;
            }

            const RType option_arg{args[0]};
            const sema::TypeKind arg_kind = types_.kind(option_arg);
            if (arg_kind == sema::TypeKind::Ref || arg_kind == sema::TypeKind::RefMut) {
                const RType inner = types_.inner(option_arg);
                const std::optional<AbiType> pointee = lower_pointee(inner);
                if (!pointee) {
                    return std::nullopt;
                }
                return AbiType{
                    .kind = AbiKind::OptionRef,
                    .name = pointer_name(pointee->name),
                    .type = type,
                    .inner = inner,
                };
            }

            return lower_option(type, option_arg);
        }

        if (def == env_.typed.prelude.result) {
            if (args.size() != 2) {
                return std::nullopt;
            }
            return lower_result(type, RType{args[0]}, RType{args[1]});
        }

        const sema::AdtInfo* info = env_.typed.adts.find(def);
        if (info != nullptr && info->repr_c && !info->is_enum) {
            return lower_struct(type);
        }
        if (info == nullptr || !info->is_enum || !args.empty()) {
            return std::nullopt;
        }

        bool payload = false;
        for (const sema::VariantInfo& variant : env_.typed.adts.variants_of(*info)) {
            if (variant.count != 0) {
                payload = true;
                break;
            }
        }
        if (payload) {
            return lower_enum_value(type, def);
        }

        const std::string tag_name(ctypes_.tag_name(info->tag));
        const auto known = std::ranges::find_if(enums_, [&](const EnumInfo& enum_info) {
            return enum_info.type == type;
        });
        if (known == enums_.end()) {
            enums_.push_back(EnumInfo{.type = type, .tag_name = tag_name});
        }
        return AbiType{
            .kind = AbiKind::Enum,
            .name = tag_name,
            .type = type,
            .inner = {},
        };
    }
    default:
        break;
    }

    if (!scalar_kind(kind)) {
        return std::nullopt;
    }

    return AbiType{
        .kind = AbiKind::Scalar,
        .name = std::string(ctypes_.name(type)),
        .type = type,
        .inner = {},
    };
}

}
