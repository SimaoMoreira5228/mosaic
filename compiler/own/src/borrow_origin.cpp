#include "borrow_origin.hpp"

#include <span>

#include "types/adt/view_shape.hpp"

namespace mosaic::own {

namespace {

sema::TypeRef place_type_of(const mir::Body& body, const mir::Place& place) {
    const auto projections = body.projections_of(place);
    if (projections.empty()) {
        return body.locals[place.local.value].type;
    }
    return projections.back().type;
}

sema::TypeRef operand_type_of(const mir::Body& body, const mir::Operand& operand) {
    if (operand.kind == mir::OperandKind::Constant) {
        return body.constant(operand.constant).type;
    }
    return place_type_of(body, operand.place);
}

bool carries_view(const mir::Body& body, const mir::Env& env, sema::TypeRef type) {
    return sema::view_shape(env.typed, body.types, type) != sema::ViewShape::None;
}

std::uint32_t single_borrowed_argument(
    const mir::Body& body,
    const mir::Env& env,
    std::span<const mir::Operand> args,
    bool& multiple
) {
    multiple = false;
    std::uint32_t found = none;
    std::uint32_t count = 0;
    for (std::uint32_t i = 0; i < args.size(); ++i) {
        if (!carries_view(body, env, operand_type_of(body, args[i]))) {
            continue;
        }
        found = i;
        ++count;
    }

    if (count == 1) {
        return found;
    }
    multiple = count > 1;
    return none;
}

}

ResultOrigins
call_result_origins(const mir::Body& body, const mir::Env& env, const mir::Call& call) {
    ResultOrigins origins;
    const auto args = body.operands_of(call.args);
    const sema::TypeRef result = place_type_of(body, call.dest);
    const sema::ViewShape result_shape = sema::view_shape(env.typed, body.types, result);
    if (result_shape == sema::ViewShape::None) {
        return origins;
    }

    if (call.callee.kind == mir::CalleeKind::Direct) {
        const sema::FnSig* sig = env.typed.sigs.fn(call.callee.def);
        if (sig == nullptr) {
            origins.all_args = true;
            return origins;
        }

        const sema::TypeRef declared = env.typed.types.ret(sig->type);
        if (sema::view_shape(env.typed, env.typed.types, declared) != sema::ViewShape::Single) {
            origins.all_args = true;
            return origins;
        }

        if (sig->receiver != front::Receiver::None) {
            if (!args.empty()) {
                origins.designated = 0;
            }
            return origins;
        }

        bool multiple = false;
        origins.designated = single_borrowed_argument(body, env, args, multiple);
        origins.all_args = multiple;
        return origins;
    }

    if (result_shape != sema::ViewShape::Single) {
        origins.all_args = true;
        origins.callee_value = true;
        return origins;
    }

    const sema::TypeKind callee_kind = body.types.kind(operand_type_of(body, call.callee.value));
    if (sema::is_fn_signature(callee_kind)) {
        bool multiple = false;
        origins.designated = single_borrowed_argument(body, env, args, multiple);
        origins.all_args = multiple;
        return origins;
    }

    if (callee_kind != sema::TypeKind::Closure) {
        origins.all_args = true;
        origins.callee_value = true;
        return origins;
    }

    origins.callee_value = true;
    bool multiple = false;
    origins.designated = single_borrowed_argument(body, env, args, multiple);
    origins.all_args = multiple;
    return origins;
}

ReturnOrigin return_origin(const mir::Body& body, const mir::Env& env) {
    if (body.kind != mir::BodyKind::Function || body.locals.empty()) {
        return {};
    }

    const sema::TypeRef ret = body.locals[mir::Body::return_local.value].type;
    if (sema::view_shape(env.typed, body.types, ret) != sema::ViewShape::Single) {
        return {};
    }

    const sema::FnSig* sig = env.typed.sigs.fn(body.def);
    if (sig == nullptr) {
        return {};
    }

    if (sig->receiver != front::Receiver::None) {
        if (body.arg_count >= 1) {
            return ReturnOrigin{.constrained = true, .designated = mir::LocalId{1}};
        }
        return {};
    }

    std::uint32_t found = none;
    std::uint32_t count = 0;
    for (std::uint32_t arg = 1; arg <= body.arg_count; ++arg) {
        if (!carries_view(body, env, body.locals[arg].type)) {
            continue;
        }
        found = arg;
        ++count;
    }

    if (count != 1) {
        return {};
    }
    return ReturnOrigin{.constrained = true, .designated = mir::LocalId{found}};
}

}
