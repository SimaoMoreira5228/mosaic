#include "exec/plan.hpp"

#include <algorithm>
#include <format>

namespace mosaic::interp {

std::optional<std::uint32_t> Plans::find_or_create(
    std::uint32_t body_index,
    std::span<const SubstEntry> subst,
    std::string& error
) {
    for (const std::uint32_t id : by_body_[body_index]) {
        if (std::ranges::equal(subst_of(plans_[id]), subst)) {
            return id;
        }
    }

    const mir::Body& body = program_.body(body_index);
    const auto locals = static_cast<std::uint32_t>(slots_.size());
    std::uint32_t cursor = 0;

    for (std::size_t i = 0; i < body.locals.size(); ++i) {
        const RType type = types_.convert(body.types, body.locals[i].type, subst);
        const Layout layout = layouts_.of(type);

        if (!type.valid() || !layout.ok()) {
            slots_.resize(locals);
            error = std::format("local _{} of this function has no concrete runtime type", i);
            return std::nullopt;
        }

        cursor = (cursor + layout.align - 1) / layout.align * layout.align;
        slots_.push_back(LocalSlot{.offset = cursor, .type = type});
        cursor += layout.size;
    }

    const auto constants = static_cast<std::uint32_t>(constants_.size());
    for (const mir::Constant& constant : body.constants) {
        constants_.push_back(types_.convert(body.types, constant.type, subst));
    }

    const auto first = static_cast<std::uint32_t>(substs_.size());
    substs_.insert(substs_.end(), subst.begin(), subst.end());

    const auto id = static_cast<std::uint32_t>(plans_.size());
    plans_.push_back(
        Plan{
            .body = body_index,
            .size =
                static_cast<std::uint32_t>((cursor + frame_align - 1) / frame_align * frame_align),
            .locals = locals,
            .constants = constants,
            .subst = first,
            .subst_count = static_cast<std::uint32_t>(subst.size()),
        }
    );
    by_body_[body_index].push_back(id);
    return id;
}

}
