#include "fuzz/corpus/corpus.hpp"

#include <filesystem>
#include <fstream>

#include "fuzz/gen/program.hpp"
#include "fuzz/oracle/process.hpp"

namespace mosaic::fuzz {

namespace {

std::string snake_case(std::string_view name) {
    std::string text(name);
    for (char& character : text) {
        if (character == '-') {
            character = '_';
        }
    }
    return text;
}

}

SavedFinding save_finding(
    const std::string& corpus_directory,
    const std::string& mosaic,
    Finding finding,
    std::uint64_t seed,
    const std::vector<std::string>& lines
) {
    std::filesystem::create_directories(corpus_directory);

    const std::string stem = corpus_directory + "/reject_fuzz_" +
        snake_case(finding_name(finding)) + "_" + std::to_string(seed);
    const std::string program_path = stem + ".mos";

    std::ofstream program(program_path, std::ios::binary | std::ios::trunc);
    program << join_lines(lines);
    program.close();

    static_cast<void>(run_process(ProcessSpec({mosaic, "fmt", program_path})));

    std::ofstream expected(stem + ".expected", std::ios::binary | std::ios::trunc);
    expected << "@stderr error[\n@exit 1\n";
    return SavedFinding{.finding = finding, .path = program_path};
}

}
