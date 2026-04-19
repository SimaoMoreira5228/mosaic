#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include "ast/ids.hpp"
#include "ids.hpp"
#include "interner.hpp"
#include "span.hpp"

namespace mosaic::sema {

enum class DefKind : std::uint8_t {
    Fn,
    Struct,
    Enum,
    Variant,
    Interface,
    Const,
    TypeAlias,
    Extend,
    Method,
    CNamespace,
    Builtin,
};

struct Def {
    DefKind kind = DefKind::Fn;
    bool is_pub = false;
    base::Symbol name = {};
    ModuleId module = {};
    std::uint32_t unit = 0;
    front::ItemId item = {};
    DefId parent = {};
    std::uint32_t index = 0;
    base::Span span = {};
    base::Span name_span = {};
};

[[nodiscard]] std::string_view def_kind_name(DefKind kind);

class DefTable {
  public:
    void reserve(std::size_t capacity) {
        defs_.reserve(capacity);
    }

    DefId add(Def def) {
        const DefId id{static_cast<std::uint32_t>(defs_.size())};
        defs_.push_back(def);
        return id;
    }

    [[nodiscard]] const Def& operator[](DefId id) const {
        return defs_[id.value];
    }

    [[nodiscard]] Def& operator[](DefId id) {
        return defs_[id.value];
    }

    [[nodiscard]] std::size_t size() const {
        return defs_.size();
    }

  private:
    std::vector<Def> defs_;
};

}
