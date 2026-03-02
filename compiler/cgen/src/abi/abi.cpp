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

std::uint32_t Abi::option_variant(std::string_view name) const {
    const sema::AdtInfo* info = env_.typed.adts.find(env_.typed.prelude.option);
    if (info == nullptr) {
        return name == "None" ? 1 : 0;
    }

    const std::span<const sema::VariantInfo> variants = env_.typed.adts.variants_of(*info);
    for (std::uint32_t index = 0; index < variants.size(); ++index) {
        if (env_.interner.resolve(variants[index].name) == name) {
            return index;
        }
    }
    return name == "None" ? 1 : 0;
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
            if (arg_kind != sema::TypeKind::Ref && arg_kind != sema::TypeKind::RefMut) {
                return std::nullopt;
            }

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

        const sema::AdtInfo* info = env_.typed.adts.find(def);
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
}

std::expected<void, Error> emit_header(const mir::Mir& mir, const mir::Env& env, std::string& out) {
    interp::TypeStore types;
    interp::Layouts layouts(types, env.typed);
    CTypes ctypes(types, layouts, env);
    Abi abi(types, layouts, ctypes, env);

    std::vector<std::string> prototypes;

    for (const mir::Body& body : mir.bodies) {
        if (body.kind != mir::BodyKind::Function || !body.def.valid()) {
            continue;
        }

        const sema::FnSig* sig = env.typed.sigs.fn(body.def);
        if (sig == nullptr || sig->export_name.empty()) {
            continue;
        }

        const RType result = types.convert(body.types, body.locals[0].type, {});
        const std::optional<AbiType> ret = abi.lower(result);
        if (!ret) {
            return std::unexpected(
                Error{
                    .code = "E-CGEN-EXPORT",
                    .message =
                        "the return type of `" + sig->export_name + "` has no C ABI lowering",
                }
            );
        }

        std::string prototype = ret->name + " " + sig->export_name + "(";

        for (std::uint32_t i = 1; i <= body.arg_count; ++i) {
            const RType param = types.convert(body.types, body.locals[i].type, {});
            const std::optional<AbiType> lowered = abi.lower(param);
            if (!lowered) {
                return std::unexpected(
                    Error{
                        .code = "E-CGEN-EXPORT",
                        .message =
                            "an argument of `" + sig->export_name + "` has no C ABI lowering",
                    }
                );
            }

            prototype += (i == 1 ? "" : ", ");
            prototype += lowered->name;
        }

        prototype += body.arg_count == 0 ? "void)" : ")";
        prototypes.push_back(std::move(prototype));
    }

    out = "#ifndef MOSAIC_EXPORTED_ABI_H\n"
          "#define MOSAIC_EXPORTED_ABI_H\n"
          "\n"
          "#include <assert.h>\n"
          "#include <stdalign.h>\n"
          "#include <stddef.h>\n"
          "#include <stdint.h>\n"
          "\n"
          "#ifdef __cplusplus\n"
          "extern \"C\" {\n"
          "#endif\n"
          "\n";

    if (abi.uses_string_view()) {
        out += "typedef struct mosaic_string_view {\n"
               "    const uint8_t* ptr;\n"
               "    size_t len;\n"
               "} mosaic_string_view;\n"
               "\n";
    }

    for (const Abi::SliceInfo& slice : abi.slices()) {
        out += "typedef struct " + slice.name + " {\n    " +
            std::string(ctypes.name(slice.element)) + "* ptr;\n    size_t len;\n} " + slice.name +
            ";\n\n";
    }

    if (abi.uses_string_view()) {
        out += "static_assert(offsetof(mosaic_string_view, ptr) == 0,\n"
               "    \"string_view ABI pointer is not first\");\n"
               "static_assert(offsetof(mosaic_string_view, len) == sizeof(void*),\n"
               "    \"string_view ABI length has unexpected padding\");\n"
               "static_assert(sizeof(mosaic_string_view) == sizeof(void*) + sizeof(size_t),\n"
               "    \"string_view ABI size is wrong for this target\");\n"
               "static_assert(alignof(mosaic_string_view) == alignof(void*),\n"
               "    \"string_view ABI alignment is wrong for this target\");\n"
               "\n";
    }

    for (const Abi::SliceInfo& slice : abi.slices()) {
        out += "static_assert(offsetof(" + slice.name +
            ", ptr) == 0,\n"
            "    \"slice ABI pointer is not first\");\n"
            "static_assert(offsetof(" +
            slice.name +
            ", len) == sizeof(void*),\n"
            "    \"slice ABI length has unexpected padding\");\n"
            "static_assert(sizeof(" +
            slice.name +
            ") == sizeof(void*) + sizeof(size_t),\n"
            "    \"slice ABI size is wrong for this target\");\n"
            "static_assert(alignof(" +
            slice.name +
            ") == alignof(void*),\n"
            "    \"slice ABI alignment is wrong for this target\");\n"
            "\n";
    }

    for (const std::string& prototype : prototypes) {
        out += prototype;
        out += ";\n";
    }
    if (!prototypes.empty()) {
        out += '\n';
    }

    out += "#ifdef __cplusplus\n"
           "}\n"
           "#endif\n"
           "\n"
           "#endif\n";
    return {};
}

}
