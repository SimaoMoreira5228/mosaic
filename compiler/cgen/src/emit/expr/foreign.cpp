#include <string>

#include "emit/generator.hpp"

namespace mosaic::cgen {

namespace {

bool wrapper_kind(sema::TypeKind kind) {
    if (kind == sema::TypeKind::Void || kind == sema::TypeKind::Never ||
        kind == sema::TypeKind::Bool || kind == sema::TypeKind::Char || sema::is_integer(kind) ||
        sema::is_float(kind)) {
        return true;
    }
    return kind == sema::TypeKind::Raw || kind == sema::TypeKind::Ref ||
        kind == sema::TypeKind::RefMut;
}

bool pointer_kind(sema::TypeKind kind) {
    return kind == sema::TypeKind::Raw || kind == sema::TypeKind::Ref ||
        kind == sema::TypeKind::RefMut;
}

}

bool Generator::is_imported_c_function(sema::DefId def) const {
    if (!def.valid() || def.value >= env_.package.defs.size()) {
        return false;
    }
    const sema::Def& data = env_.package.defs[def];
    if (data.kind != sema::DefKind::Fn && data.kind != sema::DefKind::Method) {
        return false;
    }
    if (data.unit >= env_.package.unit_modules.size()) {
        return false;
    }
    const sema::ModuleId module = env_.package.unit_modules[data.unit];
    if (module.value >= env_.package.modules.size()) {
        return false;
    }
    const base::Symbol path = env_.package.modules[module].path;
    return path.value != 0 && env_.interner.resolve(path).starts_with("c.h");
}

bool Generator::c_wrapper_supported(sema::DefId def) {
    const sema::FnSig* sig = env_.typed.sigs.fn(def);
    if (sig == nullptr || sig->has_body || sig->is_c_variadic || sig->is_c_global) {
        return false;
    }

    const RType result = types_.convert(env_.typed.types, env_.typed.types.ret(sig->type), {});
    if (!result.valid() || !wrapper_kind(types_.kind(result))) {
        return false;
    }
    for (const sema::TypeRef param : env_.typed.types.args(sig->type)) {
        const RType converted = types_.convert(env_.typed.types, param, {});
        if (!converted.valid() || !wrapper_kind(types_.kind(converted))) {
            return false;
        }
    }
    return true;
}

std::string Generator::c_wrapper_name(sema::DefId def) const {
    return "mo_cw_" + std::to_string(def.value);
}

std::string_view Generator::wrapper_type(RType type) {
    const sema::TypeKind kind = types_.kind(type);
    if (pointer_kind(kind)) {
        return "void*";
    }
    return ctypes_.name(type);
}

void Generator::emit_c_wrappers() {
    for (std::uint32_t index = 0; index < used_c_wrappers_.size(); ++index) {
        if (used_c_wrappers_[index] == 0) {
            continue;
        }
        const sema::DefId def{index};
        const sema::FnSig* sig = env_.typed.sigs.fn(def);
        if (sig == nullptr) {
            continue;
        }

        const std::string wrapper = "mo_cw_" + std::to_string(index);
        const RType result = types_.convert(env_.typed.types, env_.typed.types.ret(sig->type), {});
        const bool unit = types_.kind(result) == sema::TypeKind::Void ||
            types_.kind(result) == sema::TypeKind::Never;
        const std::string result_type =
            unit ? std::string("void") : std::string(wrapper_type(result));
        const std::span<const sema::TypeRef> params = env_.typed.types.args(sig->type);

        accessor_decls_ << result_type << ' ' << wrapper << '(';
        for (std::size_t i = 0; i < params.size(); ++i) {
            const RType param = types_.convert(env_.typed.types, params[i], {});
            accessor_decls_ << (i == 0 ? "" : ", ") << wrapper_type(param);
        }
        accessor_decls_ << (params.empty() ? "void);\n" : ");\n");

        const std::string symbol = sig->c_symbol.empty()
            ? std::string(env_.interner.resolve(env_.package.defs[def].name))
            : sig->c_symbol;

        helpers_ << result_type << ' ' << wrapper << '(';
        for (std::size_t i = 0; i < params.size(); ++i) {
            const RType param = types_.convert(env_.typed.types, params[i], {});
            helpers_ << (i == 0 ? "" : ", ") << wrapper_type(param) << " a" << i;
        }
        helpers_ << (params.empty() ? "void) {\n" : ") {\n");
        if (!unit) {
            helpers_ << "    return ";
        } else {
            helpers_ << "    ";
        }
        helpers_ << symbol << '(';
        for (std::size_t i = 0; i < params.size(); ++i) {
            helpers_ << (i == 0 ? "" : ", ") << 'a' << i;
        }
        helpers_ << ");\n}\n";
    }
}

}
