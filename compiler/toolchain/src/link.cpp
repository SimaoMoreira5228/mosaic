#include "toolchain.hpp"

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#include "lld/Common/Driver.h"
#include "target.hpp"
#include "clang/Basic/Diagnostic.h"
#include "clang/Basic/DiagnosticIDs.h"
#include "clang/Basic/DiagnosticOptions.h"
#include "clang/Driver/Compilation.h"
#include "clang/Driver/Driver.h"
#include "clang/Driver/Job.h"
#include "llvm/Support/VirtualFileSystem.h"
#include "llvm/Support/raw_ostream.h"

LLD_HAS_DRIVER(elf)
LLD_HAS_DRIVER(coff)
LLD_HAS_DRIVER(macho)
LLD_HAS_DRIVER(mingw)
LLD_HAS_DRIVER(wasm)

namespace mosaic::toolchain {

namespace {

std::string_view level_name(clang::DiagnosticsEngine::Level level) {
    switch (level) {
    case clang::DiagnosticsEngine::Ignored:
        return "";
    case clang::DiagnosticsEngine::Note:
        return "note";
    case clang::DiagnosticsEngine::Remark:
        return "remark";
    case clang::DiagnosticsEngine::Warning:
        return "warning";
    case clang::DiagnosticsEngine::Error:
        return "error";
    case clang::DiagnosticsEngine::Fatal:
        return "fatal error";
    }
    return "error";
}

class LinkDiagnosticCollector final : public clang::DiagnosticConsumer {
  public:
    explicit LinkDiagnosticCollector(std::string& text) : text_(text) {
    }

    void HandleDiagnostic(
        clang::DiagnosticsEngine::Level level,
        const clang::Diagnostic& info
    ) override {
        llvm::SmallString<256> rendered;
        info.FormatDiagnostic(rendered);
        const std::string_view name = level_name(level);
        if (!name.empty()) {
            text_ += name;
            text_ += ": ";
        }
        text_.append(rendered.data(), rendered.size());
        text_ += '\n';
        if (level >= clang::DiagnosticsEngine::Error) {
            error_ = true;
        }
    }

    [[nodiscard]] bool has_error() const {
        return error_;
    }

  private:
    std::string& text_;
    bool error_ = false;
};

std::filesystem::path self_executable() {
#ifdef _WIN32
    char buffer[MAX_PATH];
    const DWORD length = GetModuleFileNameA(nullptr, buffer, MAX_PATH);
    if (length == 0 || length == MAX_PATH) {
        return {};
    }
    return std::filesystem::path(buffer, buffer + length);
#elif defined(__APPLE__)
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string buffer(size, '\0');
    if (_NSGetExecutablePath(buffer.data(), &size) != 0) {
        return {};
    }
    std::error_code error;
    return std::filesystem::weakly_canonical(buffer.c_str(), error);
#else
    std::error_code error;
    return std::filesystem::read_symlink("/proc/self/exe", error);
#endif
}

std::string lld_program_name(const base::Target* target) {
    if (target == nullptr) {
        return "ld.lld";
    }
    if (target->os == base::TargetOs::Darwin) {
        return "ld64.lld";
    }
    if (target->os == base::TargetOs::Windows && target->libc == base::TargetLibc::Msvc) {
        return "lld-link";
    }
    if (target->arch == base::TargetArch::Wasm32) {
        return "wasm-ld";
    }
    return "ld.lld";
}

}

LinkResult link(const LinkRequest& request) {
    LinkResult result;

    std::vector<std::string> arguments;
    arguments.emplace_back("-fuse-ld=lld");
    const std::filesystem::path self = self_executable();
    if (!self.empty()) {
        arguments.push_back("--ld-path=" + self.string());
    }
    if (!request.target.empty()) {
        arguments.push_back("--target=" + request.target);
    }
    if (!request.sysroot.empty()) {
        arguments.push_back("--sysroot=" + request.sysroot);
    }
    arguments.emplace_back("-o");
    arguments.push_back(request.output);
    arguments.insert(arguments.end(), request.objects.begin(), request.objects.end());
    arguments.insert(arguments.end(), request.flags.begin(), request.flags.end());

    const std::optional<base::Target> parsed_target = request.target.empty()
        ? std::optional<base::Target>{base::Target::host()}
        : base::Target::parse(request.target);
    if (parsed_target && parsed_target->os == base::TargetOs::Linux &&
        parsed_target->libc == base::TargetLibc::Glibc && !request.sysroot.empty()) {
        arguments.push_back("--gcc-toolchain=" + request.sysroot + "/usr");
    }
    const bool musl = parsed_target && parsed_target->libc == base::TargetLibc::Musl;
    const bool shared = std::ranges::any_of(request.flags, [](const std::string& flag) {
        return flag == "-shared";
    });
    const bool explicit_linkage = std::ranges::any_of(request.flags, [](const std::string& flag) {
        return flag == "-static" || flag == "-dynamic";
    });
    if (musl && !shared && !explicit_linkage) {
        arguments.emplace_back("-static");
    }

    const bool has_library = std::ranges::any_of(request.flags, [](const std::string& flag) {
        return flag == "-lm" || flag == "-lc" || flag.starts_with("-l");
    });
    if (!has_library) {
        arguments.emplace_back("-lm");
    }

    std::vector<std::string> storage;
    storage.reserve(arguments.size() + 1);
    storage.push_back("mosaic-cc");
    storage.insert(storage.end(), arguments.begin(), arguments.end());

    std::vector<const char*> argv;
    argv.reserve(storage.size());
    for (const std::string& value : storage) {
        argv.push_back(value.c_str());
    }

    llvm::IntrusiveRefCntPtr<clang::DiagnosticIDs> ids(new clang::DiagnosticIDs());
    clang::DiagnosticOptions options;
    LinkDiagnosticCollector collector(result.diagnostics);
    clang::DiagnosticsEngine engine(ids, options, &collector, false);

    const std::string triple =
        request.target.empty() ? base::Target::host().clang_triple() : request.target;
    clang::driver::Driver driver("mosaic-cc", triple, engine);
    driver.setCheckInputsExist(true);

    std::unique_ptr<clang::driver::Compilation> compilation(driver.BuildCompilation(argv));
    if (compilation == nullptr || engine.hasErrorOccurred()) {
        return result;
    }

    const clang::driver::Command* link_job = nullptr;
    for (const clang::driver::Command& job : compilation->getJobs()) {
        const auto command_args = job.getArguments();
        const bool is_cc1 = std::ranges::any_of(command_args, [](const char* argument) {
            return std::string_view(argument) == "-cc1";
        });
        if (!is_cc1) {
            link_job = &job;
        }
    }
    if (link_job == nullptr) {
        result.diagnostics += "error: no linker job was produced\n";
        return result;
    }

    std::vector<std::string> lld_arguments;
    lld_arguments.push_back(lld_program_name(parsed_target ? &*parsed_target : nullptr));
    for (const char* argument : link_job->getArguments()) {
        lld_arguments.push_back(argument);
    }

    std::vector<const char*> lld_argv;
    lld_argv.reserve(lld_arguments.size());
    for (const std::string& value : lld_arguments) {
        lld_argv.push_back(value.c_str());
    }

    llvm::SmallString<256> out;
    llvm::SmallString<256> err;
    llvm::raw_svector_ostream out_stream(out);
    llvm::raw_svector_ostream err_stream(err);

    const lld::DriverDef drivers[] = {
        {lld::Gnu, &lld::elf::link},
        {lld::MinGW, &lld::mingw::link},
        {lld::WinLink, &lld::coff::link},
        {lld::Darwin, &lld::macho::link},
        {lld::Wasm, &lld::wasm::link},
    };
    const lld::Result linked = lld::lldMain(lld_argv, out_stream, err_stream, drivers);

    result.diagnostics.append(out.data(), out.size());
    result.diagnostics.append(err.data(), err.size());
    result.ok = linked.retCode == 0 && !collector.has_error();
    if (!result.ok && result.diagnostics.empty()) {
        result.diagnostics += "error: the embedded linker failed\n";
    }
    return result;
}

}
