#pragma once

#include <cstdint>
#include <limits>
#include <span>
#include <string_view>
#include <vector>

#include "ast/item.hpp"
#include "ids.hpp"
#include "interner.hpp"
#include "types/core/type.hpp"

namespace mosaic::sema {

inline constexpr std::uint32_t builtin_unit = std::numeric_limits<std::uint32_t>::max();

struct Payload {
    base::Symbol name;
    TypeRef type;
    base::Span span;
    base::Span name_span{};
    std::string_view deprecated{};
};

struct VariantInfo {
    base::Symbol name;
    front::VariantKind kind = front::VariantKind::Unit;
    std::uint32_t first = 0;
    std::uint32_t count = 0;
    std::string_view deprecated{};
};

struct AdtInfo {
    DefId def;
    bool is_enum = false;
    std::uint32_t unit = 0;
    std::uint32_t param_base = 0;
    std::uint32_t param_count = 0;
    std::uint32_t field_base = 0;
    std::uint32_t first = 0;
    std::uint32_t count = 0;
    bool repr_c = false;
    bool is_union = false;
    bool packed = false;
    std::uint32_t align = 0;
    bool is_state = false;
    bool is_linear = false;
    bool is_confined = false;
    bool is_arena = false;
    TypeKind tag = TypeKind::I32;
    bool tag_set = false;
};

struct VariantRef {
    DefId adt;
    std::uint32_t index = 0;

    [[nodiscard]] bool valid() const {
        return adt.valid();
    }
};

struct BuiltinVariant {
    DefId def;
    VariantRef target;
};

class AdtTable {
  public:
    void prepare(std::size_t def_count) {
        by_def_.assign(def_count, none);
    }

    AdtInfo& add(const AdtInfo& info) {
        by_def_[info.def.value] = static_cast<std::uint32_t>(infos_.size());
        infos_.push_back(info);
        return infos_.back();
    }

    [[nodiscard]] const AdtInfo* find(DefId def) const {
        if (!def.valid() || def.value >= by_def_.size() || by_def_[def.value] == none) {
            return nullptr;
        }
        return &infos_[by_def_[def.value]];
    }

    [[nodiscard]] AdtInfo* find(DefId def) {
        if (!def.valid() || def.value >= by_def_.size() || by_def_[def.value] == none) {
            return nullptr;
        }
        return &infos_[by_def_[def.value]];
    }

    [[nodiscard]] std::span<const Payload> fields(const AdtInfo& info) const {
        return std::span<const Payload>(payloads).subspan(info.first, info.count);
    }

    [[nodiscard]] std::span<const VariantInfo> variants_of(const AdtInfo& info) const {
        return std::span<const VariantInfo>(variants).subspan(info.first, info.count);
    }

    [[nodiscard]] std::span<const Payload> payload(const VariantInfo& variant) const {
        return std::span<const Payload>(payloads).subspan(variant.first, variant.count);
    }

    [[nodiscard]] const std::vector<AdtInfo>& all() const {
        return infos_;
    }

    std::vector<VariantInfo> variants;
    std::vector<Payload> payloads;
    std::vector<BuiltinVariant> builtin_variants;

  private:
    static constexpr std::uint32_t none = std::numeric_limits<std::uint32_t>::max();

    std::vector<AdtInfo> infos_;
    std::vector<std::uint32_t> by_def_;
};

}
