#include "toolchain.hpp"

#include <algorithm>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#endif

#include "target.hpp"
#include "clang/Basic/Diagnostic.h"
#include "clang/Basic/DiagnosticIDs.h"
#include "clang/Basic/DiagnosticOptions.h"
#include "clang/CodeGen/CodeGenAction.h"
#include "clang/Driver/Compilation.h"
#include "clang/Driver/Driver.h"
#include "clang/Driver/Job.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/CompilerInvocation.h"
#include "clang/Frontend/FrontendActions.h"
#include "clang/Frontend/FrontendOptions.h"
#include "clang/Frontend/Utils.h"
#include "llvm/Support/TargetSelect.h"
#include "llvm/Support/raw_ostream.h"

#ifndef MOSAIC_TOOLCHAIN_VERSION
#define MOSAIC_TOOLCHAIN_VERSION "unknown"
#endif

#ifndef MOSAIC_TOOLCHAIN_ID
#define MOSAIC_TOOLCHAIN_ID "unknown"
#endif

#ifndef MOSAIC_CLANG_RESOURCE_DIR
#define MOSAIC_CLANG_RESOURCE_DIR ""
#endif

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

class DiagnosticCollector final : public clang::DiagnosticConsumer {
  public:
    explicit DiagnosticCollector(std::string& text) : text_(text) {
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

class RecordingDependencyCollector final : public clang::DependencyCollector {
  public:
    bool needSystemDependencies() override {
        return true;
    }
};

void initialize_targets() {
    static std::once_flag once;
    std::call_once(once, [] {
        llvm::InitializeAllTargetInfos();
        llvm::InitializeAllTargets();
        llvm::InitializeAllTargetMCs();
        llvm::InitializeAllAsmParsers();
        llvm::InitializeAllAsmPrinters();
    });
}

std::vector<const char*> c_arguments(
    const std::string& program,
    const std::vector<std::string>& arguments,
    std::vector<std::string>& storage
) {
    storage.clear();
    storage.reserve(arguments.size() + 1);
    storage.push_back(program);
    storage.insert(storage.end(), arguments.begin(), arguments.end());

    std::vector<const char*> pointers;
    pointers.reserve(storage.size());
    for (const std::string& entry : storage) {
        pointers.push_back(entry.c_str());
    }
    return pointers;
}

std::unique_ptr<clang::FrontendAction> action_for(clang::frontend::ActionKind kind) {
    switch (kind) {
    case clang::frontend::EmitObj:
        return std::make_unique<clang::EmitObjAction>();
    case clang::frontend::GeneratePCH:
        return std::make_unique<clang::GeneratePCHAction>();
    default:
        return nullptr;
    }
}

struct DriverJob {
    std::string executable;
    std::vector<std::string> arguments;
    bool cc1 = false;
};

struct DriverJobs {
    bool ok = false;
    std::string diagnostics;
    std::vector<DriverJob> jobs;
};

DriverJobs driver_jobs(
    const std::vector<std::string>& arguments,
    const std::string& target,
    bool with_resource_dir
) {
    DriverJobs result;
    initialize_targets();

    std::vector<std::string> driver_args;
    driver_args.reserve(arguments.size() + 2);
    if (with_resource_dir && !info().resource_dir.empty()) {
        driver_args.push_back("-resource-dir=" + info().resource_dir);
    }
    driver_args.push_back("-fno-color-diagnostics");
    driver_args.insert(driver_args.end(), arguments.begin(), arguments.end());

    llvm::IntrusiveRefCntPtr<clang::DiagnosticIDs> ids(new clang::DiagnosticIDs());
    clang::DiagnosticOptions options;
    DiagnosticCollector collector(result.diagnostics);
    clang::DiagnosticsEngine engine(ids, options, &collector, false);

    const std::string triple = target.empty() ? base::Target::host().clang_triple() : target;
    clang::driver::Driver driver("mosaic-clang", triple, engine);
    driver.setCheckInputsExist(true);

    std::vector<std::string> storage;
    const std::vector<const char*> argv = c_arguments("mosaic-clang", driver_args, storage);
    std::unique_ptr<clang::driver::Compilation> compilation(driver.BuildCompilation(argv));
    if (compilation == nullptr || engine.hasErrorOccurred()) {
        return result;
    }

    for (const clang::driver::Command& job : compilation->getJobs()) {
        DriverJob entry;
        entry.executable = job.getExecutable();
        entry.arguments.assign(job.getArguments().begin(), job.getArguments().end());
        entry.cc1 = std::ranges::any_of(entry.arguments, [](const std::string& argument) {
            return argument == "-cc1";
        });
        result.jobs.push_back(std::move(entry));
    }

    result.ok = !result.jobs.empty() && !engine.hasErrorOccurred();
    return result;
}

const DriverJob* compiler_job(const DriverJobs& jobs) {
    for (const DriverJob& job : jobs.jobs) {
        if (job.cc1) {
            return &job;
        }
    }
    return nullptr;
}

std::shared_ptr<clang::CompilerInvocation>
make_invocation(const DriverJob& job, clang::DiagnosticsEngine& engine) {
    std::vector<std::string> cc1_storage;
    cc1_storage.reserve(job.arguments.size());
    for (const std::string& argument : job.arguments) {
        if (argument != "-cc1") {
            cc1_storage.push_back(argument);
        }
    }

    std::vector<const char*> cc1_args;
    cc1_args.reserve(cc1_storage.size());
    for (const std::string& argument : cc1_storage) {
        cc1_args.push_back(argument.c_str());
    }

    auto invocation = std::make_shared<clang::CompilerInvocation>();
    if (!clang::CompilerInvocation::CreateFromArgs(*invocation, cc1_args, engine)) {
        return nullptr;
    }
    return invocation;
}

}

std::string resolve_resource_directory(const std::string& configured) {
    std::error_code error;
    const auto has_headers = [&](const std::filesystem::path& directory) {
        return std::filesystem::is_regular_file(directory / "include" / "stddef.h", error);
    };
    if (!configured.empty() && has_headers(configured)) {
        return configured;
    }

    const std::string_view version = MOSAIC_TOOLCHAIN_VERSION;
    const std::string_view major = version.substr(0, version.find('.'));
#if defined(_WIN32)
    wchar_t module_path[32768];
    const DWORD module_length = GetModuleFileNameW(nullptr, module_path, 32768);
    const std::filesystem::path executable = module_length == 0 || module_length >= 32768
        ? std::filesystem::path{}
        : std::filesystem::path(module_path, module_path + module_length).parent_path();
#elif defined(__APPLE__)
    const std::filesystem::path executable = std::filesystem::current_path(error);
#else
    const std::filesystem::path executable =
        std::filesystem::read_symlink("/proc/self/exe", error).parent_path();
#endif

    const std::filesystem::path base = executable / "..";
    for (const std::filesystem::path& candidate :
         {base / "share" / "mosaic" / "clang" / major,
          base / "lib" / "clang" / major,
          base / "clang" / major}) {
        if (has_headers(candidate)) {
            return candidate.lexically_normal().string();
        }
    }
    return configured;
}

const ToolchainInfo& info() {
    static const ToolchainInfo value{
        .version = MOSAIC_TOOLCHAIN_VERSION,
        .id = MOSAIC_TOOLCHAIN_ID,
        .resource_dir = resolve_resource_directory(MOSAIC_CLANG_RESOURCE_DIR),
    };
    return value;
}

bool diagnostic_is_error(std::string_view diagnostics) {
    return diagnostics.find("error:") != std::string_view::npos ||
        diagnostics.find("fatal error:") != std::string_view::npos;
}

CompileResult compile(const std::vector<std::string>& arguments) {
    CompileResult result;
    const DriverJobs jobs = driver_jobs(arguments, {}, true);
    result.diagnostics = jobs.diagnostics;
    if (!jobs.ok) {
        return result;
    }

    const DriverJob* compile_job = compiler_job(jobs);
    if (compile_job == nullptr) {
        result.diagnostics += "error: no compiler job was produced\n";
        return result;
    }

    llvm::IntrusiveRefCntPtr<clang::DiagnosticIDs> ids(new clang::DiagnosticIDs());
    clang::DiagnosticOptions options;
    DiagnosticCollector collector(result.diagnostics);
    clang::DiagnosticsEngine engine(ids, options, &collector, false);

    const auto invocation = make_invocation(*compile_job, engine);
    if (!invocation) {
        return result;
    }

    std::unique_ptr<clang::FrontendAction> action =
        action_for(invocation->getFrontendOpts().ProgramAction);
    if (action == nullptr) {
        result.diagnostics += "error: unsupported C compiler action\n";
        return result;
    }

    clang::CompilerInstance compiler(invocation);
    compiler.createDiagnostics(&collector, false);

    const bool ran = compiler.ExecuteAction(*action);
    result.ok = ran && !collector.has_error();
    return result;
}

CompileResult compile_pch(
    const std::string& header,
    const std::string& output,
    const std::string& standard,
    const std::vector<std::string>& flags
) {
    std::vector<std::string> arguments;
    arguments.emplace_back("-x");
    arguments.emplace_back("c-header");
    arguments.push_back("-std=" + standard);
    arguments.insert(arguments.end(), flags.begin(), flags.end());
    arguments.emplace_back("-o");
    arguments.push_back(output);
    arguments.push_back(header);

    return compile(arguments);
}

DependencyResult dependencies(const std::vector<std::string>& arguments) {
    DependencyResult result;
    const DriverJobs jobs = driver_jobs(arguments, {}, true);
    result.diagnostics = jobs.diagnostics;
    if (!jobs.ok) {
        return result;
    }

    const DriverJob* compile_job = compiler_job(jobs);
    if (compile_job == nullptr) {
        result.diagnostics += "error: no compiler job was produced\n";
        return result;
    }

    llvm::IntrusiveRefCntPtr<clang::DiagnosticIDs> ids(new clang::DiagnosticIDs());
    clang::DiagnosticOptions options;
    DiagnosticCollector collector(result.diagnostics);
    clang::DiagnosticsEngine engine(ids, options, &collector, false);

    const auto invocation = make_invocation(*compile_job, engine);
    if (!invocation) {
        return result;
    }
    invocation->getDependencyOutputOpts().OutputFile.clear();

    clang::CompilerInstance compiler(invocation);
    compiler.createDiagnostics(&collector, false);
    const auto recorder = std::make_shared<RecordingDependencyCollector>();
    compiler.addDependencyCollector(recorder);

    clang::PreprocessOnlyAction action;
    const bool ran = compiler.ExecuteAction(action);
    result.ok = ran && !collector.has_error();
    if (result.ok) {
        const llvm::ArrayRef<std::string> found = recorder->getDependencies();
        result.files.assign(found.begin(), found.end());
    }
    return result;
}

}
