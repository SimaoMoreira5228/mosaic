#include "abi/abi.hpp"

#include <string>
#include <utility>
#include <vector>

namespace mosaic::cgen {

std::expected<void, Error>
emit_header(const mir::Mir& mir, const mir::Env& env, std::string& out, CProfile profile) {
    interp::TypeStore types;
    interp::Layouts layouts(types, env.typed);
    CTypes ctypes(types, layouts, env, profile);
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

    if (ctypes.failed()) {
        if (!ctypes.profile_error().empty()) {
            return std::unexpected(
                Error{.code = "E-CGEN-PROFILE", .message = ctypes.profile_error()}
            );
        }
        return std::unexpected(
            Error{.code = "E-CGEN-TYPE", .message = "a type has no concrete C representation"}
        );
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

    if (abi.uses_byte_view()) {
        out += "typedef struct mosaic_byte_view {\n"
               "    const uint8_t* ptr;\n"
               "    size_t len;\n"
               "} mosaic_byte_view;\n"
               "\n";
    }

    for (const Abi::SliceInfo& slice : abi.slices()) {
        out += "typedef struct " + slice.name + " {\n    " +
            std::string(ctypes.name(slice.element)) + "* ptr;\n    size_t len;\n} " + slice.name +
            ";\n\n";
    }

    for (const StructInfo& info : abi.structs()) {
        out += "typedef struct " + info.name + " " + info.name + ";\n";
    }
    if (!abi.structs().empty()) {
        out += '\n';
    }
    for (const StructInfo& info : abi.structs()) {
        out += "struct " + info.name + " {\n";
        for (std::size_t index = 0; index < info.fields.size(); ++index) {
            out += "    ";
            if (index == 0) {
                out += info.align_prefix;
            }
            out += info.fields[index].declaration;
            out += ";\n";
        }
        out += "}" + info.attribute + ";\n\n";
    }

    for (const StructInfo& info : abi.structs()) {
        out += "static_assert(sizeof(" + info.name + ") == " + std::to_string(info.size) +
            ",\n    \"" + info.name + " ABI size does not match its computed layout\");\n";
        out += "static_assert(alignof(" + info.name + ") == " + std::to_string(info.align) +
            ",\n    \"" + info.name + " ABI alignment does not match its computed layout\");\n\n";
    }

    for (const EnumValueInfo& info : abi.enum_values()) {
        out += "typedef struct " + info.name + " {\n    " + info.tag_name + " tag;\n";
        if (!info.arms.empty()) {
            out += "    union {\n";
            for (const EnumArm& arm : info.arms) {
                out += "        struct {\n";
                for (std::size_t index = 0; index < arm.fields.size(); ++index) {
                    out += "            " + arm.fields[index].name + " f" + std::to_string(index) +
                        ";\n";
                }
                out += "        } v" + std::to_string(arm.variant) + ";\n";
            }
            out += "    } u;\n";
        }
        out += "} " + info.name + ";\n\n";
    }

    for (const OptionInfo& info : abi.options()) {
        out += "typedef struct " + info.name + " {\n    uint8_t tag;\n    " + info.payload.name +
            " value;\n} " + info.name + ";\n\n";
    }
    for (const ResultInfo& info : abi.results()) {
        out += "typedef struct " + info.name + " {\n    uint8_t tag;\n    union {\n        " +
            info.ok.name + " ok;\n        " + info.err.name + " err;\n    };\n} " + info.name +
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

    if (abi.uses_byte_view()) {
        out += "static_assert(offsetof(mosaic_byte_view, ptr) == 0,\n"
               "    \"byte_view ABI pointer is not first\");\n"
               "static_assert(offsetof(mosaic_byte_view, len) == sizeof(void*),\n"
               "    \"byte_view ABI length has unexpected padding\");\n"
               "static_assert(sizeof(mosaic_byte_view) == sizeof(void*) + sizeof(size_t),\n"
               "    \"byte_view ABI size is wrong for this target\");\n"
               "static_assert(alignof(mosaic_byte_view) == alignof(void*),\n"
               "    \"byte_view ABI alignment is wrong for this target\");\n"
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

    for (const EnumValueInfo& info : abi.enum_values()) {
        out += "static_assert(offsetof(" + info.name +
            ", tag) == 0,\n"
            "    \"enum ABI tag is not first\");\n"
            "static_assert(sizeof(((" +
            info.name + "*)0)->tag) == sizeof(" + info.tag_name +
            "),\n"
            "    \"enum ABI tag width does not match its declared repr\");\n";
        for (const EnumArm& arm : info.arms) {
            std::string member = "u.v";
            member += std::to_string(arm.variant);
            out += "static_assert(offsetof(";
            out += info.name;
            out += ", ";
            out += member;
            out += ") >= sizeof(" + info.tag_name +
                "),\n"
                "    \"enum ABI union arm overlaps the tag\");\n"
                "static_assert(sizeof(";
            out += info.name;
            out += ") >= sizeof(" + info.tag_name + ") + sizeof(((";
            out += info.name;
            out += "*)0)->";
            out += member;
            out += "),\n"
                   "    \"enum ABI size is too small for its payload\");\n";
        }
        out += '\n';
    }

    for (const OptionInfo& info : abi.options()) {
        out += "static_assert(offsetof(" + info.name +
            ", tag) == 0,\n"
            "    \"option ABI tag is not first\");\n"
            "static_assert(offsetof(" +
            info.name +
            ", value) >= sizeof(uint8_t),\n"
            "    \"option ABI value overlaps the tag\");\n"
            "static_assert(sizeof(" +
            info.name + ") >= sizeof(uint8_t) + sizeof(" + info.payload.name +
            "),\n"
            "    \"option ABI size is too small for this target\");\n"
            "static_assert(alignof(" +
            info.name + ") >= alignof(" + info.payload.name +
            "),\n"
            "    \"option ABI alignment is too small for this target\");\n"
            "\n";
    }

    for (const ResultInfo& info : abi.results()) {
        out += "static_assert(offsetof(" + info.name +
            ", tag) == 0,\n"
            "    \"result ABI tag is not first\");\n"
            "static_assert(offsetof(" +
            info.name + ", ok) == offsetof(" + info.name +
            ", err),\n"
            "    \"result ABI payloads are not a union\");\n"
            "static_assert(offsetof(" +
            info.name +
            ", ok) >= sizeof(uint8_t),\n"
            "    \"result ABI payload overlaps the tag\");\n"
            "static_assert(sizeof(" +
            info.name + ") >= sizeof(uint8_t) + sizeof(" + info.ok.name +
            "),\n"
            "    \"result ABI size is too small for its payload\");\n"
            "static_assert(sizeof(" +
            info.name + ") >= sizeof(uint8_t) + sizeof(" + info.err.name +
            "),\n"
            "    \"result ABI size is too small for its payload\");\n"
            "static_assert(alignof(" +
            info.name + ") >= alignof(" + info.ok.name +
            "),\n"
            "    \"result ABI alignment is too small for this target\");\n"
            "static_assert(alignof(" +
            info.name + ") >= alignof(" + info.err.name +
            "),\n"
            "    \"result ABI alignment is too small for this target\");\n"
            "\n";
    }

    for (const std::string& prototype : prototypes) {
        out += prototype;
        out += ";\n";
    }
    if (!prototypes.empty()) {
        out += '\n';
    }

    const sema::AdtInfo* state = nullptr;
    for (const sema::AdtInfo& info : env.typed.adts.all()) {
        if (info.is_state) {
            state = &info;
            break;
        }
    }

    bool state_exported = false;
    if (state != nullptr) {
        for (const StructInfo& info : abi.structs()) {
            if (types.kind(info.type) == sema::TypeKind::Adt &&
                types.node(info.type).a == state->def.value) {
                state_exported = true;
                break;
            }
        }
    }

    if (state_exported) {
        out += "uint64_t mosaic_state_size(void);\n"
               "const char* mosaic_state_type(void);\n"
               "const char* mosaic_state_hash(void);\n"
               "void mosaic_state_init(void* state);\n"
               "\n";
    }

    out += "#ifdef __cplusplus\n"
           "}\n"
           "#endif\n"
           "\n"
           "#endif\n";
    return {};
}

}
