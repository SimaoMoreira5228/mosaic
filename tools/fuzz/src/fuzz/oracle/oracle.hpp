#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace mosaic::fuzz {

enum class Finding : std::uint8_t {
    None,
    Rejected,
    InterpCrash,
    InterpFault,
    DeadRead,
    DoubleDropFault,
    UnexpectedTrap,
    Timeout,
    Leak,
    DoubleDrop,
    CCompileError,
    CSanitizer,
    CCrash,
    OutputMismatch,
};

struct OracleConfig {
    std::string mosaic;
    std::string cc = "gcc";
    std::string work_directory;
    bool run_c = false;
};

struct Evaluation {
    Finding finding = Finding::None;
    std::string diagnostic_code;
    std::string detail;
    bool accepted = false;
};

[[nodiscard]] std::string_view finding_name(Finding finding);

[[nodiscard]] bool is_soundness_finding(Finding finding);

[[nodiscard]] Evaluation evaluate_program(
    const OracleConfig& config,
    const std::string& program_text,
    const std::string& slot_name
);

}
