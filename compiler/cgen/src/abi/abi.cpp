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

    StructInfo result{.type = type, .name = name, .fields = {}};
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
        for (const sema::VariantInfo& variant : env_.typed.adts.variants_of(*info)) {
            if (variant.count != 0) {
                return std::nullopt;
            }
        }

        const auto known = std::ranges::find_if(enums_, [&](const EnumInfo& enum_info) {
            return enum_info.type == type;
        });
        if (known == enums_.end()) {
            enums_.push_back(EnumInfo{.type = type});
        }
        return AbiType{
            .kind = AbiKind::Enum,
            .name = "int32_t",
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

void Abi::define_types() {
    if (string_view_) {
        definitions_ << "typedef struct mosaic_string_view {\n"
                        "    const uint8_t* ptr;\n"
                        "    size_t len;\n"
                        "} mosaic_string_view;\n";
    }

    for (const SliceInfo& slice : slices_) {
        definitions_ << "typedef struct " << slice.name << " {\n    " << ctypes_.name(slice.element)
                     << "* ptr;\n    size_t len;\n} " << slice.name << ";\n";
    }

    for (const StructInfo& info : structs_) {
        definitions_ << "typedef struct " << info.name << ' ' << info.name << ";\n";
    }
    for (const StructInfo& info : structs_) {
        definitions_ << "struct " << info.name << " {\n";
        for (const StructField& field : info.fields) {
            definitions_ << "    " << field.declaration << ";\n";
        }
        definitions_ << "};\n";
    }

    for (const OptionInfo& info : options_) {
        definitions_ << "typedef struct " << info.name
                     << " {\n"
                        "    uint8_t tag;\n    "
                     << info.payload.name << " value;\n} " << info.name << ";\n";
    }
    for (const ResultInfo& info : results_) {
        definitions_ << "typedef struct " << info.name
                     << " {\n"
                        "    uint8_t tag;\n"
                        "    union {\n        "
                     << info.ok.name << " ok;\n        " << info.err.name << " err;\n    };\n} "
                     << info.name << ";\n";
    }

    if (string_view_) {
        definitions_ << "_Static_assert(sizeof(mosaic_string_view) == sizeof(mo_str), "
                        "\"string_view ABI size does not match its Mosaic representation\");\n";
        definitions_ << "_Static_assert(offsetof(mosaic_string_view, ptr) == "
                        "offsetof(mo_str, ptr), \"string_view ABI pointer offset is wrong\");\n";
        definitions_ << "_Static_assert(offsetof(mosaic_string_view, len) == "
                        "offsetof(mo_str, len), \"string_view ABI length offset is wrong\");\n";
        definitions_ << "_Static_assert(_Alignof(mosaic_string_view) == _Alignof(mo_str), "
                        "\"string_view ABI alignment is wrong\");\n";
    }

    for (const SliceInfo& slice : slices_) {
        const std::string internal(ctypes_.name(slice.type));

        definitions_ << "_Static_assert(sizeof(" << slice.name << ") == sizeof(" << internal
                     << "), \"slice ABI size does not match its Mosaic representation\");\n";
        definitions_ << "_Static_assert(offsetof(" << slice.name << ", ptr) == offsetof("
                     << internal << ", ptr), \"slice ABI pointer offset is wrong\");\n";
        definitions_ << "_Static_assert(offsetof(" << slice.name << ", len) == offsetof("
                     << internal << ", len), \"slice ABI length offset is wrong\");\n";
        definitions_ << "_Static_assert(_Alignof(" << slice.name << ") == _Alignof(" << internal
                     << "), \"slice ABI alignment is wrong\");\n";
    }

    for (const EnumInfo& enum_info : enums_) {
        const std::string internal(ctypes_.name(enum_info.type));

        definitions_ << "_Static_assert(sizeof(" << internal
                     << ") == sizeof(int32_t), \"enum ABI size does not match int32_t\");\n";
        definitions_ << "_Static_assert(offsetof(" << internal
                     << ", tag) == 0, \"enum ABI tag is not first\");\n";
        definitions_ << "_Static_assert(_Alignof(" << internal
                     << ") == _Alignof(int32_t), \"enum ABI alignment is wrong\");\n";
    }

    for (const StructInfo& info : structs_) {
        const std::string internal(ctypes_.name(info.type));

        definitions_ << "_Static_assert(sizeof(" << info.name << ") == sizeof(" << internal
                     << "), \"struct ABI size does not match its Mosaic representation\");\n";
        definitions_ << "_Static_assert(_Alignof(" << info.name << ") == _Alignof(" << internal
                     << "), \"struct ABI alignment is wrong\");\n";

        for (std::size_t index = 0; index < info.fields.size(); ++index) {
            definitions_ << "_Static_assert(offsetof(" << info.name << ", "
                         << info.fields[index].name << ") == offsetof(" << internal << ", f"
                         << index << "), \"struct ABI field offset is wrong\");\n";
        }
    }

    for (const OptionInfo& info : options_) {
        const interp::Layout layout = layouts_.of(info.type);
        const sema::DefId option_def = env_.typed.prelude.option;
        const std::uint32_t some = variant_index(option_def, "Some");
        const std::string internal_payload(
            layout.ok() && layouts_.field_count(layout, some) != 0
                ? ctypes_.name(layouts_.field(layout, some, 0).type)
                : std::string_view()
        );

        definitions_ << "_Static_assert(offsetof(" << info.name
                     << ", tag) == 0, \"option ABI tag is not first\");\n";
        definitions_ << "_Static_assert(offsetof(" << info.name
                     << ", value) >= sizeof(uint8_t), \"option ABI value overlaps the tag\");\n";
        definitions_ << "_Static_assert(sizeof(" << info.name << ") >= sizeof(uint8_t) + sizeof("
                     << info.payload.name << "), \"option ABI size is too small\");\n";
        definitions_ << "_Static_assert(_Alignof(" << info.name << ") >= _Alignof("
                     << info.payload.name << "), \"option ABI alignment is too small\");\n";
        if (!internal_payload.empty()) {
            definitions_ << "_Static_assert(sizeof(" << info.payload.name << ") == sizeof("
                         << internal_payload
                         << "), \"option payload ABI size does not match its Mosaic "
                            "representation\");\n";
            definitions_ << "_Static_assert(_Alignof(" << info.payload.name << ") == _Alignof("
                         << internal_payload << "), \"option payload ABI alignment is wrong\");\n";
        }
    }

    for (const ResultInfo& info : results_) {
        const interp::Layout layout = layouts_.of(info.type);
        const sema::DefId result_def = env_.typed.prelude.result;
        const std::uint32_t ok = variant_index(result_def, "Ok");
        const std::uint32_t err = variant_index(result_def, "Err");
        const std::string internal_ok(
            layout.ok() && layouts_.field_count(layout, ok) != 0
                ? ctypes_.name(layouts_.field(layout, ok, 0).type)
                : std::string_view()
        );
        const std::string internal_err(
            layout.ok() && layouts_.field_count(layout, err) != 0
                ? ctypes_.name(layouts_.field(layout, err, 0).type)
                : std::string_view()
        );

        definitions_ << "_Static_assert(offsetof(" << info.name
                     << ", tag) == 0, \"result ABI tag is not first\");\n";
        definitions_ << "_Static_assert(offsetof(" << info.name << ", ok) == offsetof(" << info.name
                     << ", err), \"result ABI payloads are not a union\");\n";
        definitions_ << "_Static_assert(offsetof(" << info.name
                     << ", ok) >= sizeof(uint8_t), \"result ABI payload overlaps the tag\");\n";
        definitions_ << "_Static_assert(sizeof(" << info.name << ") >= sizeof(uint8_t) + sizeof("
                     << info.ok.name << "), \"result ABI size is too small for its payload\");\n";
        definitions_ << "_Static_assert(sizeof(" << info.name << ") >= sizeof(uint8_t) + sizeof("
                     << info.err.name << "), \"result ABI size is too small for its payload\");\n";
        definitions_ << "_Static_assert(_Alignof(" << info.name << ") >= _Alignof(" << info.ok.name
                     << "), \"result ABI alignment is too small\");\n";
        definitions_ << "_Static_assert(_Alignof(" << info.name << ") >= _Alignof(" << info.err.name
                     << "), \"result ABI alignment is too small\");\n";
        if (!internal_ok.empty()) {
            definitions_ << "_Static_assert(sizeof(" << info.ok.name << ") == sizeof("
                         << internal_ok
                         << "), \"result ok ABI size does not match its Mosaic "
                            "representation\");\n";
            definitions_ << "_Static_assert(_Alignof(" << info.ok.name << ") == _Alignof("
                         << internal_ok << "), \"result ok ABI alignment is wrong\");\n";
        }
        if (!internal_err.empty()) {
            definitions_ << "_Static_assert(sizeof(" << info.err.name << ") == sizeof("
                         << internal_err
                         << "), \"result err ABI size does not match its Mosaic "
                            "representation\");\n";
            definitions_ << "_Static_assert(_Alignof(" << info.err.name << ") == _Alignof("
                         << internal_err << "), \"result err ABI alignment is wrong\");\n";
        }
    }
}

}
