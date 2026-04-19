#include <string>
#include <string_view>

#include "emit/generator.hpp"

namespace mosaic::cgen {

const sema::AdtInfo* Generator::state_adt() const {
    for (const sema::AdtInfo& info : env_.typed.adts.all()) {
        if (info.is_state) {
            return &info;
        }
    }
    return nullptr;
}

void Generator::emit_state_abi() {
    const sema::AdtInfo* info = state_adt();
    if (info == nullptr || !state_type_.valid()) {
        return;
    }

    const sema::Def& def = env_.package.defs[info->def];
    const std::string_view name = env_.interner.resolve(def.name);
    const std::string c_name(ctypes_.name(state_type_));

    std::string module;
    if (def.module.value < env_.package.modules.size()) {
        module = std::string(env_.interner.resolve(env_.package.modules[def.module].path));
    }

    std::string_view hash;
    for (const TypeLayout& layout : options_.layouts) {
        if (layout.type != name) {
            continue;
        }
        if (!module.empty() && layout.module != module) {
            continue;
        }
        hash = layout.hash;
        break;
    }

    state_decls_ << "uint64_t mosaic_state_size(void);\n"
                 << "const char* mosaic_state_type(void);\n"
                 << "const char* mosaic_state_hash(void);\n"
                 << "void mosaic_state_init(void* state);\n";

    state_defs_ << "uint64_t mosaic_state_size(void) {\n    return (uint64_t)sizeof(" << c_name
                << ");\n}\n";
    state_defs_ << "const char* mosaic_state_type(void) {\n    return \"" << name << "\";\n}\n";
    state_defs_ << "const char* mosaic_state_hash(void) {\n    return \"" << hash << "\";\n}\n";
    state_defs_ << "void mosaic_state_init(void* state) {\n    memset(state, 0, sizeof(" << c_name
                << "));\n}\n";
}

}
