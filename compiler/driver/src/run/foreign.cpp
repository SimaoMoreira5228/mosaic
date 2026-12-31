#include "run/foreign.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include "ir/body.hpp"
#include "run/pipeline.hpp"
#include "toolchain.hpp"

namespace mosaic::driver {

namespace {

std::string module_path(const Compilation& compilation, const sema::Def& def) {
    const sema::Package& package = compilation.resolved.package;
    if (def.unit >= package.unit_modules.size()) {
        return {};
    }
    const sema::ModuleId module = package.unit_modules[def.unit];
    if (module.value >= package.modules.size()) {
        return {};
    }
    const base::Symbol path = package.modules[module].path;
    if (path.value == 0) {
        return {};
    }
    return std::string(compilation.interner.resolve(path));
}

std::string wrapper_key(std::string_view module, std::string_view name) {
    std::string key(module);
    key.push_back('\0');
    key += name;
    return key;
}

void append_unique(std::vector<std::string>& target, const std::string& value) {
    if (std::ranges::find(target, value) == target.end()) {
        target.push_back(value);
    }
}

void append_target_flags(std::vector<std::string>& arguments, const Compilation& compilation) {
    if (!compilation.set.target.empty()) {
        arguments.push_back("--target=" + compilation.set.target);
    }
    if (!compilation.set.sysroot.empty()) {
        arguments.push_back("--sysroot=" + compilation.set.sysroot);
    }
}

bool write_text(const std::filesystem::path& path, std::string_view text) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        return false;
    }
    stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    return stream.good();
}

}

ForeignRuntime::~ForeignRuntime() {
#ifdef _WIN32
    if (handle != nullptr) {
        FreeLibrary(static_cast<HMODULE>(handle));
    }
#else
    if (handle != nullptr) {
        dlclose(handle);
    }
#endif
    if (!scratch.empty()) {
        std::error_code error;
        std::filesystem::remove_all(scratch, error);
    }
}

std::unique_ptr<ForeignRuntime>
prepare_foreign_calls(Compilation& compilation, const mir::Mir& mir, std::string& error) {
    const SourceSet& set = compilation.set;
    if (set.c_interp_wrappers.empty()) {
        return nullptr;
    }

    std::map<std::string, const CInterpWrapper*> wrappers;
    for (const CInterpWrapper& wrapper : set.c_interp_wrappers) {
        wrappers.emplace(wrapper_key(wrapper.module, wrapper.name), &wrapper);
    }

    std::map<std::uint32_t, const CInterpWrapper*> needed;
    for (const mir::Body& body : mir.bodies) {
        for (const mir::BasicBlock& block : body.blocks) {
            const auto* call = std::get_if<mir::Call>(&block.terminator.data);
            if (call == nullptr || call->callee.kind != mir::CalleeKind::Direct) {
                continue;
            }
            const sema::DefId def = call->callee.def;
            if (!def.valid() || def.value >= compilation.resolved.package.defs.size()) {
                continue;
            }
            const sema::FnSig* sig = compilation.typed.sigs.fn(def);
            if (sig == nullptr || sig->has_body) {
                continue;
            }
            const std::string module =
                module_path(compilation, compilation.resolved.package.defs[def]);
            const std::string name(
                compilation.interner.resolve(compilation.resolved.package.defs[def].name)
            );
            const auto found = wrappers.find(wrapper_key(module, name));
            if (found != wrappers.end()) {
                needed.emplace(def.value, found->second);
            }
        }
    }

    if (needed.empty()) {
        return nullptr;
    }

    std::random_device entropy;
    std::error_code filesystem_error;
    const std::filesystem::path scratch = std::filesystem::temp_directory_path(filesystem_error) /
        ("mosaic-foreign-" + std::to_string(entropy()) + std::to_string(entropy()));
    std::filesystem::create_directories(scratch, filesystem_error);
    if (filesystem_error) {
        error = "cannot create a temporary directory for the C call shim";
        return nullptr;
    }

    auto cleanup = [&] {
        std::error_code ignored;
        std::filesystem::remove_all(scratch, ignored);
    };

    std::string source = "#include <stddef.h>\n#include <stdint.h>\n#include <string.h>\n";
    source += "#if defined(_WIN32)\n"
              "#define MO_FOREIGN_EXPORT __declspec(dllexport)\n"
              "#else\n"
              "#define MO_FOREIGN_EXPORT __attribute__((visibility(\"default\")))\n"
              "#endif\n";
    for (const std::string& header : set.includes) {
        source += "#include \"";
        source += header;
        source += "\"\n";
    }
    source +=
        "typedef void (*mo_callback_dispatch_fn)(void*, uint64_t, uint8_t*, const uint8_t*);\n";
    source += "static mo_callback_dispatch_fn mo_callback_dispatch = 0;\n";
    source += "static void* mo_callback_host = 0;\n";
    source +=
        "MO_FOREIGN_EXPORT void mo_callback_bind(void* host, mo_callback_dispatch_fn dispatch) {\n";
    source += "    mo_callback_host = host;\n";
    source += "    mo_callback_dispatch = dispatch;\n";
    source += "}\n\n";

    for (const auto& entry : needed) {
        source += entry.second->code;
        source += "\n";
    }

    const std::filesystem::path source_path = scratch / "foreign.c";
    if (!write_text(source_path, source)) {
        cleanup();
        error = "cannot write the C call shim source";
        return nullptr;
    }

    const std::filesystem::path object_path = scratch / "foreign.o";
    std::vector<std::string> compile_arguments{
        "-std=" + set.standard,
        "-O2",
        "-fPIC",
        "-c",
        source_path.string(),
        "-o",
        object_path.string(),
    };
    append_target_flags(compile_arguments, compilation);
    for (const std::string& define : set.defines) {
        compile_arguments.push_back("-D" + define);
    }
    for (const std::string& directory : set.include_dirs) {
        compile_arguments.push_back("-I" + directory);
    }

    const mosaic::toolchain::CompileResult compiled = mosaic::toolchain::compile(compile_arguments);
    if (!compiled.ok) {
        cleanup();
        error = "the embedded C compiler could not build the C call shim:\n" + compiled.diagnostics;
        return nullptr;
    }

    std::vector<std::string> objects{object_path.string()};
    std::vector<std::string> link_flags{"-shared", "-fPIC"};
    std::set<std::string> compiled_sources;
    std::size_t unit_index = 0;
    for (const CImportUnit& unit : set.c_units) {
        for (const std::string& input : unit.sources) {
            if (!compiled_sources.insert(input).second) {
                continue;
            }
            const std::filesystem::path object = scratch / std::format("unit_{}.o", unit_index++);
            std::vector<std::string> arguments;
            arguments.push_back("-std=" + unit.standard);
            arguments.push_back("-O2");
            arguments.push_back("-fPIC");
            for (const std::string& flag : unit.flags) {
                arguments.push_back(flag);
            }
            for (const std::string& define : unit.defines) {
                arguments.push_back("-D" + define);
            }
            for (const std::string& directory : unit.include_dirs) {
                arguments.push_back("-I" + directory);
            }
            append_target_flags(arguments, compilation);
            arguments.push_back("-c");
            arguments.push_back(input);
            arguments.push_back("-o");
            arguments.push_back(object.string());

            const mosaic::toolchain::CompileResult unit_compiled =
                mosaic::toolchain::compile(arguments);
            if (!unit_compiled.ok) {
                cleanup();
                error = "the embedded C compiler could not build imported C source `" + input +
                    "`:\n" + unit_compiled.diagnostics;
                return nullptr;
            }
            objects.push_back(object.string());
        }
        for (const std::string& flag : unit.link_flags) {
            append_unique(link_flags, flag);
        }
    }

#ifdef _WIN32
    constexpr std::string_view extension = ".dll";
#elif defined(__APPLE__)
    constexpr std::string_view extension = ".dylib";
#else
    constexpr std::string_view extension = ".so";
#endif
    const std::filesystem::path library =
        scratch / (std::string("libmosaic_foreign") + std::string(extension));
    const mosaic::toolchain::LinkResult linked = mosaic::toolchain::link(
        mosaic::toolchain::LinkRequest{
            .output = library.string(),
            .objects = objects,
            .flags = link_flags,
            .target = set.target,
            .sysroot = set.sysroot,
        }
    );
    if (!linked.ok) {
        cleanup();
        error = "the embedded linker could not build the C call shim:\n" + linked.diagnostics;
        return nullptr;
    }

    auto runtime = std::make_unique<ForeignRuntime>();
    runtime->scratch = scratch.string();
#ifdef _WIN32
    runtime->handle = LoadLibraryA(library.string().c_str());
    if (runtime->handle == nullptr) {
        cleanup();
        error = "cannot load the C call shim";
        return nullptr;
    }
#else
    runtime->handle = dlopen(library.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (runtime->handle == nullptr) {
        const char* message = dlerror();
        cleanup();
        error = std::string("cannot load the C call shim: ") +
            (message != nullptr ? message : "unknown error");
        return nullptr;
    }
#endif

    void (*bind)(void*, interp::ForeignDispatch) = nullptr;
#ifdef _WIN32
    FARPROC bind_raw = GetProcAddress(static_cast<HMODULE>(runtime->handle), "mo_callback_bind");
    if (bind_raw == nullptr) {
        error = "the C call shim is missing `mo_callback_bind`";
        return nullptr;
    }
    std::memcpy(&bind, &bind_raw, sizeof bind);
#else
    void* bind_raw = dlsym(runtime->handle, "mo_callback_bind");
    if (bind_raw == nullptr) {
        error = "the C call shim is missing `mo_callback_bind`";
        return nullptr;
    }
    std::memcpy(&bind, &bind_raw, sizeof bind);
#endif
    runtime->bind_callback = bind;

    for (const auto& [def, wrapper] : needed) {
        void (*invoke)(std::uint8_t*, const std::uint8_t*) = nullptr;
#ifdef _WIN32
        FARPROC raw =
            GetProcAddress(static_cast<HMODULE>(runtime->handle), wrapper->symbol.c_str());
        if (raw == nullptr) {
            error = "the C call shim is missing `" + wrapper->symbol + "`";
            return nullptr;
        }
        std::memcpy(&invoke, &raw, sizeof invoke);
#else
        void* raw = dlsym(runtime->handle, wrapper->symbol.c_str());
        if (raw == nullptr) {
            error = "the C call shim is missing `" + wrapper->symbol + "`";
            return nullptr;
        }
        std::memcpy(&invoke, &raw, sizeof invoke);
#endif
        runtime->calls_.push_back(interp::ForeignCall{.def = def, .invoke = invoke});
    }
    return runtime;
}

void configure_foreign_options(ForeignRuntime* runtime, interp::Options& options) {
    if (runtime == nullptr || runtime->bind_callback == nullptr) {
        return;
    }

    options.foreign_context = runtime;
    options.bind_foreign = [](void* context, void* host, interp::ForeignDispatch dispatch) {
        static_cast<ForeignRuntime*>(context)->bind_callback(host, dispatch);
    };
}

}
