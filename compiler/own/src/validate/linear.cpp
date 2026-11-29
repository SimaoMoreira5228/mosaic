#include <algorithm>
#include <span>

#include "validate/validator.hpp"

namespace mosaic::own {

namespace {

constexpr int max_linear_depth = 16;

}

void Validator::require_consumed(const mir::RequireConsumed& required) {
    bool indirect = false;
    const std::uint32_t path = path_of(required.place, indirect);
    if (indirect && required.overwrite) {
        fail("a linear value behind a reference is overwritten");
    }
    if (indirect || !facts_.paths[path].tracked) {
        return;
    }

    if ((path_state_[path] & place_state::available) != 0) {
        fail("a linear value is still available where it must be consumed");
    }

    for (std::uint32_t i = path; i < facts_.paths[path].end; ++i) {
        if (facts_.paths[i].tracked) {
            path_state_[i] = place_state::consumed;
        }
    }
}

void Validator::mark_consumed(const mir::MarkConsumed& marked) {
    bool indirect = false;
    const std::uint32_t path = path_of(marked.place, indirect);
    if (indirect) {
        return;
    }

    for (std::uint32_t i = path; i < facts_.paths[path].end; ++i) {
        if (facts_.paths[i].tracked) {
            path_state_[i] = place_state::consumed;
        }
    }
}

bool Validator::owns_linear(sema::TypeRef type, int depth) const {
    std::vector<LinearFrame> frames;
    return linear_in(type, frames, depth);
}

bool Validator::linear_in(sema::TypeRef type, std::vector<LinearFrame>& frames, int depth) const {
    if (depth > max_linear_depth) {
        return false;
    }

    const sema::TypeTable& types = body_.types;
    switch (types.kind(type)) {
    case sema::TypeKind::Array:
        return linear_in(types.element(type), frames, depth + 1);
    case sema::TypeKind::Distinct:
        return linear_in(types.underlying(type), frames, depth + 1);
    case sema::TypeKind::Param:
        return param_is_linear(type, frames, depth);
    case sema::TypeKind::Adt:
        return adt_is_linear(type, frames, depth);
    case sema::TypeKind::Closure:
        return closure_is_linear(body_.types.node(type).a, frames, depth + 1);
    default:
        return false;
    }
}

bool Validator::closure_is_linear(
    std::uint32_t id,
    std::vector<LinearFrame>& frames,
    int depth
) const {
    const sema::ClosureInfo& info = typed_.closures.info(id);
    if (!info.consumes_captures()) {
        return false;
    }

    for (const sema::Capture& capture : typed_.closures.captures_of(info)) {
        if (linear_in(capture.type, frames, depth)) {
            return true;
        }
    }
    return false;
}

bool Validator::param_is_linear(
    sema::TypeRef type,
    std::vector<LinearFrame>& frames,
    int depth
) const {
    const sema::TypeNode node = body_.types.node(type);
    if (frames.empty()) {
        return declared_linear(node);
    }

    const LinearFrame frame = frames.back();
    const sema::AdtInfo& info = *frame.info;
    const bool declared_here = node.b == info.unit && node.a >= info.param_base &&
        node.a - info.param_base < frame.args.size();
    if (!declared_here) {
        return declared_linear(node);
    }

    const sema::TypeRef argument = frame.args[node.a - info.param_base];
    frames.pop_back();
    const bool linear = linear_in(argument, frames, depth + 1);
    frames.push_back(frame);
    return linear;
}

bool Validator::declared_linear(const sema::TypeNode& node) const {
    const bool known =
        node.b < typed_.units.size() && node.a < typed_.units[node.b].linear_params.size();
    return known && typed_.units[node.b].linear_params[node.a] != 0;
}

bool Validator::adt_is_linear(
    sema::TypeRef type,
    std::vector<LinearFrame>& frames,
    int depth
) const {
    const sema::TypeTable& types = body_.types;
    const sema::DefId def = types.adt_def(type);
    const std::span<const sema::TypeRef> args = types.args(type);

    if (typed_.prelude.is_structural_wrapper(def)) {
        return std::ranges::any_of(args, [&](sema::TypeRef arg) {
            return linear_in(arg, frames, depth + 1);
        });
    }

    const sema::AdtInfo* info = typed_.adts.find(def);
    if (info == nullptr || info->is_union) {
        return false;
    }
    if (info->is_linear) {
        return true;
    }

    frames.push_back(LinearFrame{.info = info, .args = args});
    const bool linear = payloads_linear(*info, frames, depth);
    frames.pop_back();
    return linear;
}

bool Validator::payloads_linear(
    const sema::AdtInfo& info,
    std::vector<LinearFrame>& frames,
    int depth
) const {
    const auto holds_linear = [&](std::span<const sema::Payload> payloads) {
        return std::ranges::any_of(payloads, [&](const sema::Payload& payload) {
            return linear_in(payload.type, frames, depth + 1);
        });
    };

    if (!info.is_enum) {
        return holds_linear(typed_.adts.fields(info));
    }

    return std::ranges::any_of(
        typed_.adts.variants_of(info),
        [&](const sema::VariantInfo& variant) {
            return holds_linear(typed_.adts.payload(variant));
        }
    );
}

}
