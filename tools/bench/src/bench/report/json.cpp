#include "bench/report/json.hpp"

#include <format>
#include <string>

namespace mosaic::bench {

std::string render_json(const Report& report) {
    std::string out = "{\n";
    out += "  \"version\": 1,\n";
    out += std::format("  \"corpus_files\": {},\n", report.files);
    out += std::format("  \"corpus_lines\": {},\n", report.lines);
    out += std::format("  \"corpus_bytes\": {},\n", report.bytes);
    out += std::format("  \"counters\": {},\n", report.counters ? "true" : "false");
    out += "  \"phases\": [\n";

    for (std::size_t i = 0; i < report.phases.size(); ++i) {
        const PhaseReport& phase = report.phases[i];

        out += std::format("    {{\"name\": \"{}\", ", phase.name);
        out += std::format("\"lines_per_second\": {:.1f}, ", phase.lines_per_second());
        out += std::format("\"bytes_per_second\": {:.1f}, ", phase.bytes_per_second());
        out += std::format("\"wall_seconds\": {:.6f}, ", phase.seconds);
        if (phase.instructions.has_value()) {
            out += std::format("\"instructions\": {}, ", *phase.instructions);
            out += std::format(
                "\"instructions_per_line\": {:.3f}, ",
                phase.instructions_per_line().value_or(0.0)
            );
        } else {
            out += "\"instructions\": null, \"instructions_per_line\": null, ";
        }
        out += std::format("\"digest\": \"{:016x}\"}}", phase.digest);
        out += i + 1 < report.phases.size() ? ",\n" : "\n";
    }

    out += "  ]\n}\n";
    return out;
}

}
