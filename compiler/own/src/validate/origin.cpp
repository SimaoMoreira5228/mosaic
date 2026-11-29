#include "validate/origin.hpp"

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

}
