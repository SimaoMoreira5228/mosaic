#pragma once

#include <cstdint>
#include <limits>
#include <span>
#include <vector>

#include "types/core/typed.hpp"
#include "types/store.hpp"

namespace mosaic::interp {

enum class LayoutState : std::uint8_t {
    Unset,
    Busy,
    Done,
    Bad,
};

struct Layout {
    std::uint32_t size = 0;
    std::uint32_t align = 1;
    std::uint32_t shape = 0;
    std::uint32_t variants = 0;
    std::uint32_t tag_size = 4;
    sema::TypeKind tag = sema::TypeKind::I32;
    bool is_enum = false;
    bool is_union = false;
    LayoutState state = LayoutState::Unset;

    [[nodiscard]] bool ok() const {
        return state == LayoutState::Done;
    }
};

struct Field {
    std::uint32_t offset = 0;
    RType type;
};

class Layouts {
  public:
    Layouts(TypeStore& types, const sema::Typed& typed) : types_(types), typed_(typed) {
    }

    [[nodiscard]] Layout of(RType type);

    [[nodiscard]] std::uint32_t size_of(RType type) {
        return of(type).size;
    }

    [[nodiscard]] Field
    field(const Layout& layout, std::uint32_t variant, std::uint32_t index) const;

    [[nodiscard]] std::uint32_t field_count(const Layout& layout, std::uint32_t variant) const;

  private:
    struct Shape {
        std::uint32_t first = 0;
        std::uint32_t count = 0;
    };

    void compute(RType type);
    void compute_adt(RType type, Layout& layout);
    void compute_closure(RType type, Layout& layout);

    [[nodiscard]] bool place_fields(
        std::span<const RType> types,
        std::uint32_t start,
        Layout& layout,
        std::vector<Field>& out
    );
    [[nodiscard]] bool
    place_packed_fields(std::span<const RType> types, Layout& layout, std::vector<Field>& out);
    [[nodiscard]] bool
    place_union_fields(std::span<const RType> types, Layout& layout, std::vector<Field>& out);

    void commit(Layout& layout, const std::vector<std::vector<Field>>& groups);

    TypeStore& types_;
    const sema::Typed& typed_;
    std::vector<Layout> cache_;
    std::vector<Shape> shapes_;
    std::vector<Field> fields_;
};

}
