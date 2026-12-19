#include "fuzz/oracle/oracle.hpp"

#include <fstream>

#include "fuzz/oracle/ledger.hpp"
#include "fuzz/oracle/process.hpp"

namespace mosaic::fuzz {

namespace {

#if defined(__SANITIZE_ADDRESS__) || defined(__SANITIZE_THREAD__)
constexpr bool sanitizer_reserves_address_space = true;
#else
constexpr bool sanitizer_reserves_address_space = false;
#endif

constexpr std::uint64_t interpreter_memory_limit = 4000000000ULL;
constexpr int trap_exit_code = 134;
constexpr int fault_exit_code = 70;

bool write_text(const std::string& path, const std::string& text) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        return false;
    }

    stream << text;
    return stream.good();
}

std::string first_diagnostic_code(const std::string& diagnostics) {
    const std::string marker = "error[";
    const std::size_t start = diagnostics.find(marker);
    if (start == std::string::npos) {
        return "E-UNKNOWN";
    }

    const std::size_t from = start + marker.size();
    const std::size_t end = diagnostics.find(']', from);
    if (end == std::string::npos) {
        return "E-UNKNOWN";
    }
    return diagnostics.substr(from, end - from);
}

std::string excerpt(const std::string& text) {
    constexpr std::size_t limit = 400;
    if (text.size() <= limit) {
        return text;
    }
    return text.substr(0, limit);
}

Evaluation judge_interpreter(const ProcessResult& run) {
    Evaluation evaluation;
    evaluation.accepted = true;

    if (run.timed_out) {
        evaluation.finding = Finding::Timeout;
        evaluation.detail = "interpreter run timed out";
        return evaluation;
    }

    if (run.signal != 0) {
        evaluation.finding = Finding::InterpCrash;
        evaluation.detail = "interpreter died with signal " + std::to_string(run.signal);
        return evaluation;
    }

    if (run.err.find("E-PARANOID-DEAD-READ") != std::string::npos) {
        evaluation.finding = Finding::DeadRead;
        evaluation.detail = excerpt(run.err);
        return evaluation;
    }

    if (run.err.find("E-PARANOID-DOUBLE-DROP") != std::string::npos) {
        evaluation.finding = Finding::DoubleDropFault;
        evaluation.detail = excerpt(run.err);
        return evaluation;
    }

    if (run.exit_code == trap_exit_code) {
        evaluation.finding = Finding::UnexpectedTrap;
        evaluation.detail = excerpt(run.err);
        return evaluation;
    }

    if (run.exit_code != 0) {
        evaluation.finding = Finding::InterpFault;
        evaluation.detail = "exit " + std::to_string(run.exit_code) + ": " + excerpt(run.err);
        return evaluation;
    }

    const LedgerVerdict ledger = check_drop_ledger(run.out);
    if (ledger.double_dropped) {
        evaluation.finding = Finding::DoubleDrop;
        evaluation.detail = ledger.detail;
    } else if (ledger.leaked) {
        evaluation.finding = Finding::Leak;
        evaluation.detail = ledger.detail;
    }
    return evaluation;
}

Evaluation judge_c(
    const OracleConfig& config,
    const std::string& program_path,
    const std::string& slot_name,
    const std::string& interpreter_output
) {
    Evaluation evaluation;
    evaluation.accepted = true;

    const std::string c_path = config.work_directory + "/" + slot_name + ".c";
    const std::string exe_path = config.work_directory + "/" + slot_name + ".bin";

    const ProcessResult emitted =
        run_process(ProcessSpec({config.mosaic, "emit-c", program_path, "-o", c_path}));
    if (emitted.exit_code != 0) {
        evaluation.finding = Finding::CCompileError;
        evaluation.detail = "emit-c failed: " + excerpt(emitted.err);
        return evaluation;
    }

    ProcessSpec compile_spec(
        {config.cc,
         "-g",
         "-O0",
         "-fsanitize=address,undefined",
         "-fno-sanitize-recover=undefined",
         c_path,
         "-o",
         exe_path,
         "-lm",
         "-pthread"}
    );
    compile_spec.timeout = std::chrono::milliseconds(60000);
    const ProcessResult compiled = run_process(compile_spec);
    if (compiled.exit_code != 0) {
        evaluation.finding = Finding::CCompileError;
        evaluation.detail = excerpt(compiled.err);
        return evaluation;
    }

    ProcessSpec run_spec({exe_path});
    run_spec.environment = {"ASAN_OPTIONS=detect_stack_use_after_return=1:detect_leaks=1"};
    const ProcessResult ran = run_process(run_spec);

    const bool sanitizer_report = ran.err.find("Sanitizer") != std::string::npos ||
        ran.err.find("runtime error") != std::string::npos;
    if (sanitizer_report) {
        evaluation.finding = Finding::CSanitizer;
        evaluation.detail = excerpt(ran.err);
    } else if (ran.signal != 0 || ran.timed_out) {
        evaluation.finding = Finding::CCrash;
        evaluation.detail = "generated C died with signal " + std::to_string(ran.signal);
    } else if (ran.out != interpreter_output) {
        evaluation.finding = Finding::OutputMismatch;
        evaluation.detail = "interpreter and generated C printed different output";
    }
    return evaluation;
}

}

std::string_view finding_name(Finding finding) {
    switch (finding) {
    case Finding::None:
        return "none";
    case Finding::Rejected:
        return "rejected";
    case Finding::InterpCrash:
        return "interp-crash";
    case Finding::InterpFault:
        return "interp-fault";
    case Finding::DeadRead:
        return "dead-read";
    case Finding::DoubleDropFault:
        return "double-drop-fault";
    case Finding::UnexpectedTrap:
        return "unexpected-trap";
    case Finding::Timeout:
        return "timeout";
    case Finding::Leak:
        return "leak";
    case Finding::DoubleDrop:
        return "double-drop";
    case Finding::CCompileError:
        return "c-compile-error";
    case Finding::CSanitizer:
        return "c-sanitizer";
    case Finding::CCrash:
        return "c-crash";
    case Finding::OutputMismatch:
        return "output-mismatch";
    }
    return "none";
}

bool is_soundness_finding(Finding finding) {
    return finding != Finding::None && finding != Finding::Rejected;
}

Evaluation evaluate_program(
    const OracleConfig& config,
    const std::string& program_text,
    const std::string& slot_name
) {
    Evaluation evaluation;
    const std::string program_path = config.work_directory + "/" + slot_name + ".mos";
    if (!write_text(program_path, program_text)) {
        evaluation.finding = Finding::InterpFault;
        evaluation.detail = "cannot write " + program_path;
        return evaluation;
    }

    const ProcessResult checked = run_process(ProcessSpec({config.mosaic, "check", program_path}));
    if (checked.exit_code != 0) {
        evaluation.finding = Finding::Rejected;
        evaluation.diagnostic_code = first_diagnostic_code(checked.err);
        return evaluation;
    }

    ProcessSpec run_spec({config.mosaic, "run", "--paranoid", program_path});
    if (!sanitizer_reserves_address_space) {
        run_spec.address_space_limit = interpreter_memory_limit;
    }
    const ProcessResult run = run_process(run_spec);
    evaluation = judge_interpreter(run);
    if (evaluation.finding != Finding::None || !config.run_c) {
        return evaluation;
    }

    return judge_c(config, program_path, slot_name, run.out);
}

}
