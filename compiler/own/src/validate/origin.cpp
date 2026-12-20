#include "validate/origin.hpp"
#include "analyze/walk.hpp"

#include <algorithm>
#include <span>

#include "types/adt/view_shape.hpp"

namespace mosaic::own {

namespace {

sema::TypeRef place_type(const mir::Body& body, const mir::Place& place) {
    const auto projections = body.projections_of(place);
    if (projections.empty()) {
        return body.locals[place.local.value].type;
    }
    return projections.back().type;
}

sema::TypeRef operand_type(const mir::Body& body, const mir::Operand& operand) {
    if (operand.kind == mir::OperandKind::Constant) {
        return body.constant(operand.constant).type;
    }
    return place_type(body, operand.place);
}

sema::ViewShape view_shape_of(const mir::Body& body, const mir::Env& env, sema::TypeRef type) {
    return sema::view_shape(env.typed, body.types, type);
}

struct ArgumentViewScan {
    bool multiple = false;
    std::uint32_t lone = none;
};

ArgumentViewScan scan_argument_views(
    const mir::Body& body,
    const mir::Env& env,
    std::span<const mir::Operand> args
) {
    ArgumentViewScan scan;
    for (std::uint32_t i = 0; i < args.size(); ++i) {
        const sema::TypeRef type = operand_type(body, args[i]);
        if (view_shape_of(body, env, type) == sema::ViewShape::None) {
            continue;
        }
        if (scan.lone == none) {
            scan.lone = i;
        } else {
            scan.multiple = true;
        }
    }
    if (scan.multiple) {
        scan.lone = none;
    }
    return scan;
}

}

ValidatorCallOrigin
validator_call_origin(const mir::Body& body, const mir::Env& env, const mir::Call& call) {
    ValidatorCallOrigin origin;
    const auto args = body.operands_of(call.args);
    const sema::ViewShape result = view_shape_of(body, env, place_type(body, call.dest));
    if (result == sema::ViewShape::None) {
        return origin;
    }

    if (call.callee.kind == mir::CalleeKind::Direct) {
        const sema::FnSig* sig = env.typed.sigs.fn(call.callee.def);
        if (sig == nullptr) {
            origin.all_arguments = true;
            return origin;
        }

        const sema::TypeRef declared = env.typed.types.ret(sig->type);
        if (sema::view_shape(env.typed, env.typed.types, declared) != sema::ViewShape::Single) {
            origin.all_arguments = true;
            return origin;
        }

        if (sig->receiver != front::Receiver::None) {
            if (!args.empty()) {
                origin.argument = 0;
            }
            return origin;
        }

        const ArgumentViewScan scan = scan_argument_views(body, env, args);
        origin.argument = scan.lone;
        origin.all_arguments = scan.multiple;
        return origin;
    }

    if (result != sema::ViewShape::Single) {
        origin.all_arguments = true;
        origin.callee = true;
        return origin;
    }

    const sema::TypeKind callee = body.types.kind(operand_type(body, call.callee.value));
    if (sema::is_fn_signature(callee)) {
        const ArgumentViewScan scan = scan_argument_views(body, env, args);
        origin.argument = scan.lone;
        origin.all_arguments = scan.multiple;
        return origin;
    }

    if (callee != sema::TypeKind::Closure) {
        origin.all_arguments = true;
        origin.callee = true;
        return origin;
    }

    origin.callee = true;
    const ArgumentViewScan scan = scan_argument_views(body, env, args);
    origin.argument = scan.lone;
    origin.all_arguments = scan.multiple;
    return origin;
}

ValidatorReturnOrigin validator_return_origin(const mir::Body& body, const mir::Env& env) {
    if (body.kind != mir::BodyKind::Function || body.locals.empty()) {
        return {};
    }

    const sema::TypeRef ret = body.locals[mir::Body::return_local.value].type;
    if (view_shape_of(body, env, ret) != sema::ViewShape::Single) {
        return {};
    }

    const sema::FnSig* sig = env.typed.sigs.fn(body.def);
    if (sig == nullptr) {
        return {};
    }

    if (sig->receiver != front::Receiver::None) {
        if (body.arg_count >= 1) {
            return ValidatorReturnOrigin{.constrained = true, .designated = mir::LocalId{1}};
        }
        return {};
    }

    mir::LocalId found{};
    std::uint32_t count = 0;
    for (std::uint32_t arg = 1; arg <= body.arg_count; ++arg) {
        if (view_shape_of(body, env, body.locals[arg].type) == sema::ViewShape::None) {
            continue;
        }
        found = mir::LocalId{arg};
        ++count;
    }

    if (count != 1) {
        return {};
    }
    return ValidatorReturnOrigin{.constrained = true, .designated = found};
}

namespace {

bool validator_view_handle(const mir::Body& body, sema::TypeRef type) {
    const sema::TypeKind kind = body.types.kind(type);
    return sema::is_slice(kind) || kind == sema::TypeKind::StringView ||
        kind == sema::TypeKind::CStringView || kind == sema::TypeKind::ByteView;
}

bool validator_summary_owns_storage(
    const mir::Body& body,
    const mir::Env& env,
    sema::TypeRef type,
    std::size_t depth
) {
    if (depth >= 8) {
        return true;
    }
    const sema::TypeTable& types = body.types;
    const sema::TypeKind kind = types.kind(type);
    if (sema::is_primitive(kind) && kind != sema::TypeKind::String) {
        return false;
    }
    switch (kind) {
    case sema::TypeKind::Ref:
    case sema::TypeKind::RefMut:
    case sema::TypeKind::Slice:
    case sema::TypeKind::SliceMut:
        return false;
    case sema::TypeKind::Param: {
        const sema::TypeNode node = types.node(type);
        if (node.b >= env.typed.units.size()) {
            return true;
        }
        const std::vector<std::uint8_t>& bounds = env.typed.units[node.b].view_bounds;
        return node.a >= bounds.size() || bounds[node.a] != 0;
    }
    case sema::TypeKind::Distinct:
        return validator_summary_owns_storage(body, env, types.underlying(type), depth + 1);
    case sema::TypeKind::Adt: {
        for (const sema::TypeRef arg : types.args(type)) {
            if (validator_summary_owns_storage(body, env, arg, depth + 1)) {
                return true;
            }
        }
        const sema::AdtInfo* info = env.typed.adts.find(types.adt_def(type));
        if (info == nullptr || info->is_union) {
            return true;
        }
        const auto any_payload = [&](std::span<const sema::Payload> payloads) {
            return std::ranges::any_of(payloads, [&](const sema::Payload& payload) {
                return validator_summary_owns_storage(body, env, payload.type, depth + 1);
            });
        };
        if (!info->is_enum) {
            return any_payload(env.typed.adts.fields(*info));
        }
        return std::ranges::any_of(
            env.typed.adts.variants_of(*info),
            [&](const sema::VariantInfo& variant) {
                return any_payload(env.typed.adts.payload(variant));
            }
        );
    }
    default:
        return true;
    }
}

bool validator_placed_owns_storage(
    const mir::Body& body,
    const mir::Env& env,
    const mir::Place& place
) {
    const auto projections = body.projections_of(place);
    const sema::TypeRef type =
        projections.empty() ? body.locals[place.local.value].type : projections.back().type;
    return validator_summary_owns_storage(body, env, type, 0);
}

bool validator_body_borrows_storage(
    const mir::Body& body,
    const mir::Env& env,
    mir::LocalId designated
) {
    const auto owns_place = [&](const mir::Place& place) {
        if (place.local != designated) {
            return false;
        }
        return validator_placed_owns_storage(body, env, place);
    };
    for (const mir::BasicBlock& block : body.blocks) {
        for (const mir::Statement& statement : body.statements_of(block)) {
            const auto* assign = std::get_if<mir::Assign>(&statement.data);
            if (assign == nullptr) {
                continue;
            }

            if (const auto* borrow = std::get_if<mir::Borrow>(&assign->value)) {
                if (borrow->kind != mir::BorrowKind::Raw && borrow->place.local == designated) {
                    return true;
                }
            }

            if (const auto* slice = std::get_if<mir::Subslice>(&assign->value)) {
                if (slice->place.local == designated &&
                    !validator_view_handle(body, place_type(body, slice->place))) {
                    return true;
                }
            }

            bool owned = false;
            each_rvalue_operand(body, assign->value, [&](const mir::Operand& operand) {
                if (operand.kind != mir::OperandKind::Constant && owns_place(operand.place)) {
                    owned = true;
                }
            });
            if (owned) {
                return true;
            }
        }

        bool owned = false;
        each_terminator_operand(body, block.terminator, [&](const mir::Operand& operand) {
            if (operand.kind != mir::OperandKind::Constant && owns_place(operand.place)) {
                owned = true;
            }
        });
        if (owned) {
            return true;
        }
    }
    return false;
}

}

ViewStorageSummaries validator_view_storage(const mir::Mir& mir, const mir::Env& env) {
    ViewStorageSummaries summaries;
    for (const mir::Body& body : mir.bodies) {
        if (body.kind != mir::BodyKind::Function || !body.def.valid() || body.has_errors) {
            continue;
        }
        const ValidatorReturnOrigin origin = validator_return_origin(body, env);
        if (!origin.constrained) {
            continue;
        }
        summaries.emplace(
            body.def.value,
            validator_body_borrows_storage(body, env, origin.designated)
        );
    }
    return summaries;
}

}
