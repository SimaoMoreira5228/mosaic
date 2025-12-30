#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#include "diagnostics.hpp"
#include "format.hpp"
#include "source_map.hpp"

namespace {

constexpr int exit_ok = 0;
constexpr int exit_failure = 1;
constexpr int exit_usage = 2;

bool read_file(const std::filesystem::path& path, std::string& contents) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        return false;
    }

    contents.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    return !stream.bad();
}

bool write_file(const std::filesystem::path& path, const std::string& contents) {
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    if (!stream) {
        return false;
    }

    stream << contents;
    return stream.good();
}

bool update_requested() {
    const char* value = std::getenv("MOSAIC_UPDATE_GOLDEN");
    return value != nullptr && std::string(value) != "0" && !std::string(value).empty();
}

bool format_text(const std::string& text, std::string& output) {
    mosaic::base::Diagnostics diagnostics;
    const auto result = mosaic::fmt::format_source(mosaic::base::FileId{0}, text, diagnostics);
    if (!result) {
        std::cerr << mosaic::fmt::format_error_message(result.error()) << '\n';
        return false;
    }

    output = *result;
    return true;
}

}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: fmt_golden_runner <case-directory>\n";
        return exit_usage;
    }

    const std::filesystem::path directory = argv[1];
    const std::filesystem::path input_path = directory / "input.mos";
    const std::filesystem::path expected_path = directory / "expected.mos";

    std::string input;
    if (!read_file(input_path, input)) {
        std::cerr << "cannot read " << input_path << '\n';
        return exit_failure;
    }

    std::string actual;
    if (!format_text(input, actual)) {
        return exit_failure;
    }

    if (update_requested()) {
        if (!write_file(expected_path, actual)) {
            std::cerr << "cannot write " << expected_path << '\n';
            return exit_failure;
        }
        return exit_ok;
    }

    std::string expected;
    if (!read_file(expected_path, expected)) {
        std::cerr << "missing " << expected_path << "; run with MOSAIC_UPDATE_GOLDEN=1\n";
        return exit_failure;
    }

    if (expected != actual) {
        std::cerr << "golden mismatch for " << directory << "\n--- expected\n"
                  << expected << "--- actual\n"
                  << actual << "--- rerun with MOSAIC_UPDATE_GOLDEN=1 to accept\n";
        return exit_failure;
    }

    std::string again;
    if (!format_text(actual, again) || again != actual) {
        std::cerr << "formatting is not idempotent for " << directory << '\n';
        return exit_failure;
    }
    return exit_ok;
}
