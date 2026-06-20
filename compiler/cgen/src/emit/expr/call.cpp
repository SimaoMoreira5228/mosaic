#include "emit/generator.hpp"

namespace mosaic::cgen {

namespace {

bool promotes_to_int(sema::TypeKind kind) {
    switch (kind) {
    case sema::TypeKind::Bool:
    case sema::TypeKind::Byte:
    case sema::TypeKind::I8:
    case sema::TypeKind::U8:
    case sema::TypeKind::I16:
    case sema::TypeKind::U16:
    case sema::TypeKind::CChar:
    case sema::TypeKind::CUChar:
    case sema::TypeKind::CShort:
    case sema::TypeKind::CUShort:
        return true;
    default:
        return false;
    }
}

bool promotes_to_double(sema::TypeKind kind) {
    return kind == sema::TypeKind::F32 || kind == sema::TypeKind::CFloat;
}

}

void Generator::emit_call(const mir::Call& call) {
    const bool direct = call.callee.kind == mir::CalleeKind::Direct;

    if (direct && env_.package.defs[call.callee.def].kind == sema::DefKind::Builtin) {
        emit_print(call);
        flush_moves();
        body_ << "    goto bb" << call.target.value << ";\n";
        return;
    }

    const Val dest = place_val(call.dest, 0);
    if (!dest.ok) {
        return;
    }

    if (direct) {
        emit_direct_call(call, dest);
    } else {
        emit_indirect_call(call, dest);
    }
}

bool Generator::emit_args(const mir::Call& call, std::uint32_t first) {
    vals_.clear();

    const std::span<const mir::Operand> args = frame_.body->operands_of(call.args);
    for (std::size_t i = 0; i < args.size(); ++i) {
        const Val value = operand_val(args[i], first + static_cast<std::uint32_t>(i));
        if (!value.ok) {
            return false;
        }
        vals_.push_back(value);
    }
    return true;
}

void Generator::finish_call(const mir::Call& call, std::uint32_t target, std::string_view prefix) {
    const Instance inst = instances_[target];
    const mir::Body& callee = mir_.bodies[inst.body];
    const std::size_t extra = prefix.empty() ? 0 : 1;

    if (callee.arg_count != vals_.size() + extra) {
        line_fault("E-INTERP-ARITY", "a call passes the wrong number of arguments");
        return;
    }

    const Val dest = place_val(call.dest, 0);
    const sema::TypeKind kind = types_.kind(dest.type);
    const bool unit = kind == sema::TypeKind::Void || kind == sema::TypeKind::Never;

    body_ << "    ";
    if (!unit) {
        body_ << text(dest) << " = ";
    }
    body_ << instance_name(target) << '(' << prefix;
    for (std::size_t i = 0; i < vals_.size(); ++i) {
        body_ << (i == 0 && extra == 0 ? "" : ", ") << text(vals_[i]);
    }
    body_ << ");\n";
    close_call(call);
}

void Generator::close_call(const mir::Call& call) {
    flush_moves();
    mark_assigned(call.dest);

    if (call.target.valid()) {
        body_ << "    goto bb" << call.target.value << ";\n";
    } else {
        line_fault("E-INTERP-CONTROL", "control flow reached a missing block");
    }
}

void Generator::emit_extern_call(const mir::Call& call, sema::DefId def, const Val& dest) {
    const sema::FnSig* sig = env_.typed.sigs.fn(def);
    if (sig == nullptr) {
        line_fault("E-INTERP-NO-BODY", "an external function has no signature");
        return;
    }

    const RType result = types_.convert(env_.typed.types, env_.typed.types.ret(sig->type), {});
    const sema::TypeKind kind = types_.kind(result);
    const bool unit = kind == sema::TypeKind::Void || kind == sema::TypeKind::Never;

    body_ << "    ";
    if (!unit) {
        body_ << text(dest) << " = ";
        if (kind == sema::TypeKind::Raw) {
            body_ << '(' << ctypes_.name(result) << ')';
        }
    }
    if (sig->is_c_global) {
        if (used_globals_.size() <= def.value) {
            used_globals_.resize(def.value + 1, 0);
        }
        used_globals_[def.value] = 1;
        body_ << "mo_global_" << def.value;
    } else if (!sig->c_symbol.empty()) {
        body_ << sig->c_symbol;
    } else {
        body_ << env_.interner.resolve(env_.package.defs[def].name);
    }
    body_ << '(';

    const std::span<const sema::TypeRef> params = env_.typed.types.args(sig->type);
    for (std::size_t i = 0; i < vals_.size(); ++i) {
        if (i > 0) {
            body_ << ", ";
        }

        if (i >= params.size()) {
            const sema::TypeKind argument = types_.kind(vals_[i].type);
            if (promotes_to_double(argument)) {
                body_ << "(double)";
            } else if (promotes_to_int(argument)) {
                body_ << "(int)";
            }
            body_ << text(vals_[i]);
            continue;
        }

        const RType param = types_.convert(env_.typed.types, params[i], {});
        if (param.valid() && types_.kind(param) == sema::TypeKind::Raw) {
            body_ << "(void*)";
        }
        body_ << text(vals_[i]);
    }
    body_ << ");\n";
    close_call(call);
}

void Generator::emit_direct_call(const mir::Call& call, const Val& dest) {
    static_cast<void>(dest);
    if (!emit_args(call, 2)) {
        return;
    }

    if (!build_subst(call.callee.type_args)) {
        line_fault("E-INTERP-TYPE", "a generic argument has no concrete runtime type");
        return;
    }

    const sema::DefId def = call.callee.def;
    std::uint32_t body = def.value < by_def_.size() ? by_def_[def.value] : no_body;

    const std::span<const mir::Operand> args = frame_.body->operands_of(call.args);
    if (body == no_body && !args.empty() && args[0].kind != mir::OperandKind::Constant) {
        body = resolve_method(def, vals_[0].type);
    }

    if (body == no_body && is_c_function(def)) {
        emit_extern_call(call, def, dest);
        return;
    }

    if (body == no_body) {
        const std::string_view name = env_.interner.resolve(env_.package.defs[def].name);
        line_fault(
            "E-INTERP-NO-BODY",
            "`" + std::string(name) + "` has no body to run (extern or interface method)"
        );
        return;
    }

    finish_call(call, instance(body, call_subst_), {});
}

void Generator::emit_indirect_call(const mir::Call& call, const Val& dest) {
    static_cast<void>(dest);
    const Val callee = operand_val(call.callee.value, 1);
    if (!callee.ok) {
        return;
    }

    if (!emit_args(call, 2)) {
        return;
    }

    RType type = callee.type;
    std::string pointer(text(callee));

    if (types_.kind(type) == sema::TypeKind::Ref || types_.kind(type) == sema::TypeKind::RefMut) {
        type = types_.inner(type);
        if (types_.kind(type) == sema::TypeKind::Fn) {
            pointer = "(*" + pointer + ")";
        }
    } else if (types_.kind(type) == sema::TypeKind::Closure) {
        pointer = "(&" + pointer + ")";
    }

    if (types_.kind(type) == sema::TypeKind::Closure) {
        const std::uint32_t closure = types_.node(type).a;
        const std::uint32_t body = closure < by_closure_.size() ? by_closure_[closure] : no_body;
        if (body == no_body) {
            line_fault("E-INTERP-NO-BODY", "this closure has no lowered body");
            return;
        }

        call_subst_ = types_.closure_subst(type);
        const std::uint32_t target = instance(body, call_subst_);
        finish_call(call, target, pointer);
        return;
    }

    if (types_.kind(type) != sema::TypeKind::Fn) {
        line_fault("E-INTERP-CALL", "an indirect call through a value that is not callable");
        return;
    }

    const Val target = place_val(call.dest, 0);
    const sema::TypeKind result = types_.kind(target.type);
    const bool unit = result == sema::TypeKind::Void || result == sema::TypeKind::Never;

    body_ << "    ";
    if (!unit) {
        body_ << text(target) << " = ";
    }
    body_ << pointer << '(';
    for (std::size_t i = 0; i < vals_.size(); ++i) {
        body_ << (i == 0 ? "" : ", ") << text(vals_[i]);
    }
    body_ << ");\n";
    close_call(call);
}

void Generator::emit_drop(const mir::DropIfAvailable& drop) {
    const mir::LocalId local = drop.place.local;
    if (!drop.place.projections.empty() || !is_flagged(local)) {
        return;
    }

    const RType type = frame_.locals[local.value];
    const std::uint32_t body = drop_body(type);
    const mir::Body& callee = mir_.bodies[body];
    if (callee.arg_count != 1) {
        return;
    }

    call_subst_.clear();
    const sema::DefId adt{types_.node(type).a};
    const sema::AdtInfo* info = env_.typed.adts.find(adt);
    const std::span<const std::uint32_t> args = types_.words(type);
    for (std::uint32_t i = 0; info != nullptr && i < info->param_count && i < args.size(); ++i) {
        call_subst_.push_back(
            SubstEntry{.unit = info->unit, .index = info->param_base + i, .type = RType{args[i]}}
        );
    }

    const sema::TypeKind receiver = callee.types.kind(callee.locals[1].type);
    const bool by_pointer = receiver == sema::TypeKind::Ref || receiver == sema::TypeKind::RefMut;
    const std::uint32_t target = instance(body, call_subst_);

    body_ << "    if (d" << local.value << ") {\n        d" << local.value << " = 0;\n        "
          << instance_name(target) << '(' << (by_pointer ? "&" : "") << 'l' << local.value
          << ");\n    }\n";
}

void Generator::emit_entry(std::uint32_t body_index) {
    const std::uint32_t id = instance(body_index, {});
    const mir::Body& body = mir_.bodies[body_index];
    const RType type = convert(body, body.locals[0].type, {});
    const sema::TypeKind kind = types_.kind(type);
    const std::uint32_t range_start = static_cast<std::uint32_t>(functions_.view().size());

    const auto record = [&] {
        if (!failed_) {
            module_ranges_.push_back(
                ModuleRange{
                    .unit = body.unit,
                    .start = range_start,
                    .end = static_cast<std::uint32_t>(functions_.view().size()),
                    .name = "main",
                }
            );
        }
    };

    if (kind == sema::TypeKind::Void || kind == sema::TypeKind::Never) {
        functions_ << "int main(void) {\n    " << instance_name(id) << "();\n    return 0;\n}\n";
        record();
        return;
    }

    functions_ << "int main(void) {\n    " << ctypes_.name(type) << " r = " << instance_name(id)
               << "();\n";

    if (sema::is_integer(kind)) {
        Buffer& out = slot(0);
        out.clear();
        out << 'r';
        functions_ << "    return (int)(";
        unsigned_cast(functions_, Val{.slot = 0, .type = type, .ok = true});
        functions_ << " & UINT64_C(255));\n}\n";
        record();
        return;
    }

    const sema::DefId def{kind == sema::TypeKind::Adt ? types_.node(type).a : sema::DefId::none};
    const sema::AdtInfo* info = env_.typed.adts.find(def);
    const auto err = env_.interner.find("Err");

    if (def == env_.typed.prelude.result && info != nullptr && err) {
        const auto variants = env_.typed.adts.variants_of(*info);
        for (std::size_t i = 0; i < variants.size(); ++i) {
            if (variants[i].name == *err) {
                functions_ << "    if (r.tag == " << i << ") {\n        fputs(\"error: `main` "
                           << "returned an error\\n\", stderr);\n        return 1;\n    }\n";
            }
        }
    }

    functions_ << "    (void)r;\n    return 0;\n}\n";
    record();
}

}
