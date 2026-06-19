#include "abi/abi.hpp"

#include <cstddef>
#include <string>

namespace mosaic::cgen {

void Abi::define_types() {
    if (string_view_) {
        definitions_ << "typedef struct mosaic_string_view {\n"
                        "    const uint8_t* ptr;\n"
                        "    size_t len;\n"
                        "} mosaic_string_view;\n";
    }

    if (byte_view_) {
        definitions_ << "typedef struct mosaic_byte_view {\n"
                        "    const uint8_t* ptr;\n"
                        "    size_t len;\n"
                        "} mosaic_byte_view;\n";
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
        for (std::size_t index = 0; index < info.fields.size(); ++index) {
            definitions_ << "    ";
            if (index == 0) {
                definitions_ << info.align_prefix;
            }
            definitions_ << info.fields[index].declaration << ";\n";
        }
        definitions_ << "}" << info.attribute << ";\n";
    }

    for (const EnumValueInfo& info : enum_values_) {
        definitions_ << "typedef struct " << info.name << " {\n    " << info.tag_name << " tag;\n";
        if (!info.arms.empty()) {
            definitions_ << "    union {\n";
            for (const EnumArm& arm : info.arms) {
                definitions_ << "        struct {\n";
                for (std::size_t index = 0; index < arm.fields.size(); ++index) {
                    definitions_ << "            " << arm.fields[index].name << " f" << index
                                 << ";\n";
                }
                definitions_ << "        } v" << arm.variant << ";\n";
            }
            definitions_ << "    } u;\n";
        }
        definitions_ << "} " << info.name << ";\n";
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

    if (byte_view_) {
        definitions_ << "_Static_assert(sizeof(mosaic_byte_view) == sizeof(mo_bytes), "
                        "\"byte_view ABI size does not match its Mosaic representation\");\n";
        definitions_ << "_Static_assert(offsetof(mosaic_byte_view, ptr) == "
                        "offsetof(mo_bytes, ptr), \"byte_view ABI pointer offset is wrong\");\n";
        definitions_ << "_Static_assert(offsetof(mosaic_byte_view, len) == "
                        "offsetof(mo_bytes, len), \"byte_view ABI length offset is wrong\");\n";
        definitions_ << "_Static_assert(_Alignof(mosaic_byte_view) == _Alignof(mo_bytes), "
                        "\"byte_view ABI alignment is wrong\");\n";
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

        definitions_ << "_Static_assert(sizeof(" << internal << ") == sizeof(" << enum_info.tag_name
                     << "), \"enum ABI size does not match its declared repr\");\n";
        definitions_ << "_Static_assert(offsetof(" << internal
                     << ", tag) == 0, \"enum ABI tag is not first\");\n";
        definitions_ << "_Static_assert(_Alignof(" << internal << ") == _Alignof("
                     << enum_info.tag_name << "), \"enum ABI alignment is wrong\");\n";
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

    for (const EnumValueInfo& info : enum_values_) {
        const std::string internal(ctypes_.name(info.type));

        definitions_ << "_Static_assert(sizeof(" << info.name << ") == sizeof(" << internal
                     << "), \"enum ABI size does not match its Mosaic representation\");\n";
        definitions_ << "_Static_assert(_Alignof(" << info.name << ") == _Alignof(" << internal
                     << "), \"enum ABI alignment is wrong\");\n";
        definitions_ << "_Static_assert(offsetof(" << info.name << ", tag) == offsetof(" << internal
                     << ", tag), \"enum ABI tag offset is wrong\");\n";
        definitions_ << "_Static_assert(sizeof(((" << info.name << "*)0)->tag) == sizeof((("
                     << internal << "*)0)->tag), \"enum ABI tag size is wrong\");\n";

        for (const EnumArm& arm : info.arms) {
            const std::string member = "u.v" + std::to_string(arm.variant);
            definitions_ << "_Static_assert(offsetof(" << info.name << ", " << member
                         << ") == offsetof(" << internal << ", " << member
                         << "), \"enum ABI union arm offset is wrong\");\n";
            definitions_ << "_Static_assert(sizeof(((" << info.name << "*)0)->" << member
                         << ") == sizeof(((" << internal << "*)0)->" << member
                         << "), \"enum ABI union arm size is wrong\");\n";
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
