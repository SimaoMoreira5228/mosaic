#include "bench/report/table.hpp"

#include <format>
#include <string>

namespace mosaic::bench {

std::string render_table(const Report& report) {
    std::string out = std::format(
        "corpus: {} files, {} lines, {} bytes ({} example programs); {} repetitions\n",
        report.files,
        report.lines,
        report.bytes,
        report.examples,
        report.repetitions
    );
    out += std::format(
        "{:<8} {:>12} {:>14} {:>10} {:>14}\n",
        "phase",
        "lines/s",
        "bytes/s",
        "wall ms",
        "instr/line"
    );

    for (const PhaseReport& phase : report.phases) {
        const auto per_line = phase.instructions_per_line();
        const std::string instructions =
            per_line.has_value() ? std::format("{:.1f}", *per_line) : std::string("n/a");

        out += std::format(
            "{:<8} {:>12.0f} {:>14.0f} {:>10.2f} {:>14}\n",
            phase.name,
            phase.lines_per_second(),
            phase.bytes_per_second(),
            phase.seconds * 1000.0,
            instructions
        );
    }

    if (!report.counters) {
        out += "instruction counters unavailable; reporting wall time only\n";
    }
    return out;
}

}
