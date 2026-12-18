#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <vector>

#include "emit.hpp"
#include "ir/env.hpp"
#include "text/buffer.hpp"
#include "types/ctypes.hpp"
#include "types/layout.hpp"
#include "types/store.hpp"

namespace mosaic::cgen {

enum class AbiKind : std::uint8_t {
    Void,
    Scalar,
    Pointer,
    StringView,
    ByteView,
    Slice,
    CString,
    OptionRef,
    Enum,
    EnumValue,
    Struct,
    OptionValue,
    ResultValue,
};

struct AbiType {
    AbiKind kind = AbiKind::Void;
    std::string name;
    RType type;
    RType inner;
};

struct StructField {
    std::string name;
    std::string declaration;
};

struct StructInfo {
    RType type;
    std::string name;
    std::vector<StructField> fields;
    std::string attribute;
    std::string align_prefix;
    std::uint32_t size = 0;
    std::uint32_t align = 1;
};

struct PayloadInfo {
    RType type;
    AbiKind kind = AbiKind::Scalar;
    std::string name;
};

struct OptionInfo {
    RType type;
    std::string name;
    PayloadInfo payload;
};

struct ResultInfo {
    RType type;
    std::string name;
    PayloadInfo ok;
    PayloadInfo err;
};

struct EnumArm {
    std::uint32_t variant = 0;
    std::vector<PayloadInfo> fields;
};

struct EnumValueInfo {
    RType type;
    std::string name;
    std::string tag_name;
    std::vector<EnumArm> arms;
};

class Abi {
  public:
    struct SliceInfo {
        RType type;
        RType element;
        std::string name;
    };

    struct EnumInfo {
        RType type;
        std::string tag_name;
    };

    Abi(interp::TypeStore& types, interp::Layouts& layouts, CTypes& ctypes, const mir::Env& env) :
        types_(types), layouts_(layouts), ctypes_(ctypes), env_(env) {
    }

    [[nodiscard]] std::optional<AbiType> lower(RType type);

    void define_types();

    [[nodiscard]] const Buffer& definitions() const {
        return definitions_;
    }

    [[nodiscard]] bool uses_string_view() const {
        return string_view_;
    }

    [[nodiscard]] bool uses_byte_view() const {
        return byte_view_;
    }

    [[nodiscard]] const std::vector<SliceInfo>& slices() const {
        return slices_;
    }

    [[nodiscard]] const std::vector<EnumInfo>& enums() const {
        return enums_;
    }

    [[nodiscard]] const std::vector<EnumValueInfo>& enum_values() const {
        return enum_values_;
    }

    [[nodiscard]] const std::vector<StructInfo>& structs() const {
        return structs_;
    }

    [[nodiscard]] const std::vector<OptionInfo>& options() const {
        return options_;
    }

    [[nodiscard]] const std::vector<ResultInfo>& results() const {
        return results_;
    }

    [[nodiscard]] const OptionInfo* option_info(RType type) const;
    [[nodiscard]] const ResultInfo* result_info(RType type) const;
    [[nodiscard]] const EnumValueInfo* enum_value_info(RType type) const;

    [[nodiscard]] std::uint32_t option_some() const {
        return option_variant("Some");
    }

    [[nodiscard]] std::uint32_t option_none() const {
        return option_variant("None");
    }

    [[nodiscard]] std::uint32_t result_ok() const {
        return result_variant("Ok");
    }

    [[nodiscard]] std::uint32_t result_err() const {
        return result_variant("Err");
    }

  private:
    [[nodiscard]] std::uint32_t variant_index(sema::DefId def, std::string_view name) const;
    [[nodiscard]] std::uint32_t option_variant(std::string_view name) const;
    [[nodiscard]] std::uint32_t result_variant(std::string_view name) const;
    [[nodiscard]] std::optional<AbiType> lower_pointee(RType type);
    [[nodiscard]] std::optional<AbiType> lower_struct(RType type);
    [[nodiscard]] std::optional<AbiType> lower_enum_value(RType type, sema::DefId def);
    [[nodiscard]] std::optional<PayloadInfo> lower_payload(RType type);
    [[nodiscard]] std::optional<PayloadInfo> lower_enum_payload(RType type);
    [[nodiscard]] std::optional<AbiType> lower_option(RType type, RType payload);
    [[nodiscard]] std::optional<AbiType> lower_result(RType type, RType ok, RType err);
    [[nodiscard]] std::string container_component(std::string_view name) const;
    [[nodiscard]] std::string struct_name(sema::DefId def);
    [[nodiscard]] std::string enum_name(sema::DefId def);
    [[nodiscard]] bool
    field_type(RType type, std::string& base, std::string& suffix, std::size_t depth);
    [[nodiscard]] std::string slice_name(RType element);

    interp::TypeStore& types_;
    interp::Layouts& layouts_;
    CTypes& ctypes_;
    const mir::Env& env_;
    bool string_view_ = false;
    bool byte_view_ = false;
    std::vector<SliceInfo> slices_;
    std::vector<EnumInfo> enums_;
    std::vector<EnumValueInfo> enum_values_;
    std::vector<StructInfo> structs_;
    std::vector<OptionInfo> options_;
    std::vector<ResultInfo> results_;
    std::vector<std::string> struct_names_;
    std::vector<std::string> enum_names_;
    std::vector<std::uint8_t> struct_state_;
    std::vector<std::uint8_t> enum_state_;
    Buffer definitions_;
};

[[nodiscard]] std::expected<void, Error> emit_header(
    const mir::Mir& mir,
    const mir::Env& env,
    std::string& out,
    CProfile profile = CProfile::Portable
);

}
