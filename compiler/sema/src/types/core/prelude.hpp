#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

#include "ast/tuple.hpp"
#include "ids.hpp"
#include "interner.hpp"
#include "package/package.hpp"
#include "types/core/type.hpp"

namespace mosaic::sema {

enum class InterfaceClass : std::uint8_t {
    None,
    Copy,
    Eq,
    Ordered,
    Arithmetic,
    Opaque,
    Linear,
    Detached,
};

class Prelude {
  public:
    void build(const Package& package, const base::Interner& interner);

    [[nodiscard]] TypeKind kind_of(DefId def) const {
        return def.valid() && def.value < kinds_.size() ? kinds_[def.value] : TypeKind::Error;
    }

    [[nodiscard]] InterfaceClass interface_of(DefId def) const {
        const bool known = def.valid() && def.value < interfaces_.size();
        return known ? interfaces_[def.value] : InterfaceClass::None;
    }

    [[nodiscard]] DefId def_of(TypeKind kind) const {
        if (kind == TypeKind::Slice) {
            return slice;
        }
        if (kind == TypeKind::SliceMut) {
            return slice_mut;
        }
        return is_primitive(kind) ? primitive_defs_[static_cast<std::size_t>(kind)] : DefId{};
    }

    [[nodiscard]] std::span<const DefId> defs_of(InterfaceClass kind) const {
        return interface_defs_[static_cast<std::size_t>(kind)];
    }

    [[nodiscard]] std::size_t tuple_arity(DefId def) const {
        for (std::size_t index = 0; index < tuples.size(); ++index) {
            if (tuples[index] == def) {
                return index + front::min_tuple_arity;
            }
        }
        return 0;
    }

    [[nodiscard]] bool is_tuple(DefId def) const {
        return tuple_arity(def) != 0;
    }

    [[nodiscard]] DefId tuple_def(std::size_t arity) const {
        return tuples[arity - front::min_tuple_arity];
    }

    [[nodiscard]] bool is_structural_wrapper(DefId def) const {
        return def == option || def == result || is_tuple(def);
    }

    std::array<DefId, front::max_tuple_arity - front::min_tuple_arity + 1> tuples;
    DefId option;
    DefId result;
    DefId slice;
    DefId slice_mut;
    DefId fn_interface;
    DefId fn_once_interface;
    DefId from_interface;

  private:
    std::vector<TypeKind> kinds_;
    std::vector<InterfaceClass> interfaces_;
    std::array<DefId, primitive_count> primitive_defs_;
    std::array<std::vector<DefId>, 8> interface_defs_;
};

}
